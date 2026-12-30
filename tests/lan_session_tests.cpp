#include "network/LanDiscovery.hpp"
#include "network/LanSession.hpp"

#include <chrono>
#include <cstdlib>
#include <functional>
#include <iostream>
#include <thread>

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <winsock2.h>
#include <ws2tcpip.h>
#else
#include <arpa/inet.h>
#include <sys/socket.h>
#include <unistd.h>
using SOCKET = int;
constexpr SOCKET INVALID_SOCKET = -1;
constexpr int SOCKET_ERROR = -1;
#endif

namespace
{
using chess::network::Event;
using chess::network::EventType;
using chess::network::LanDiscovery;
using chess::network::LanSession;

void closeSocket(SOCKET socket)
{
    if (socket == INVALID_SOCKET)
        return;
#ifdef _WIN32
    closesocket(socket);
#else
    close(socket);
#endif
}

bool sendAll(SOCKET socket, const char* data, std::size_t bytes)
{
    while (bytes)
    {
        const int sent = send(socket, data, static_cast<int>(bytes), 0);
        if (sent <= 0)
            return false;
        data += sent;
        bytes -= static_cast<std::size_t>(sent);
    }
    return true;
}

bool sendFrame(SOCKET socket, const std::string& payload)
{
    const auto size = htonl(static_cast<std::uint32_t>(payload.size()));
    return sendAll(socket, reinterpret_cast<const char*>(&size), sizeof(size)) &&
           sendAll(socket, payload.data(), payload.size());
}

// Sends a frame header declaring `declaredSize` bytes to follow without actually
// sending that many body bytes. Used to simulate a hostile or buggy peer that lies
// about its payload length, either to probe oversized-allocation handling or to
// simulate a connection that drops mid-frame.
bool sendFrameHeader(SOCKET socket, std::uint32_t declaredSize)
{
    const auto bytes = htonl(declaredSize);
    return sendAll(socket, reinterpret_cast<const char*>(&bytes), sizeof(bytes));
}

bool receiveAllRaw(SOCKET socket, char* data, std::size_t bytes)
{
    while (bytes)
    {
        const int received = recv(socket, data, static_cast<int>(bytes), 0);
        if (received <= 0)
            return false;
        data += received;
        bytes -= static_cast<std::size_t>(received);
    }
    return true;
}

// Drains one length-prefixed frame without interpreting it; used by malicious/buggy
// scripted peers to consume the real handshake frames before misbehaving.
bool drainFrame(SOCKET socket)
{
    std::uint32_t bytes{};
    if (!receiveAllRaw(socket, reinterpret_cast<char*>(&bytes), sizeof(bytes)))
        return false;
    std::string payload(ntohl(bytes), '\0');
    return receiveAllRaw(socket, payload.data(), payload.size());
}

struct ScriptedClient
{
    SOCKET peerSocket{INVALID_SOCKET};
    std::thread worker;

    ~ScriptedClient()
    {
        stop();
    }

    bool start(const std::string& address, std::uint16_t port, std::function<void(SOCKET)> script)
    {
        peerSocket = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
        if (peerSocket == INVALID_SOCKET)
            return false;
        sockaddr_in target{};
        target.sin_family = AF_INET;
        target.sin_port = htons(port);
        if (inet_pton(AF_INET, address.c_str(), &target.sin_addr) != 1 ||
            connect(peerSocket, reinterpret_cast<sockaddr*>(&target), sizeof(target)) == SOCKET_ERROR)
        {
            closeSocket(peerSocket);
            peerSocket = INVALID_SOCKET;
            return false;
        }
        worker = std::thread(
            [this, script = std::move(script)]
            {
                script(peerSocket);
                closeSocket(peerSocket);
                peerSocket = INVALID_SOCKET;
            });
        return true;
    }

    void stop()
    {
        if (worker.joinable())
            worker.join();
        if (peerSocket != INVALID_SOCKET)
        {
            closeSocket(peerSocket);
            peerSocket = INVALID_SOCKET;
        }
    }
};

struct ScriptedServer
{
    SOCKET listenSocket{INVALID_SOCKET};
    std::thread worker;

    ~ScriptedServer()
    {
        stop();
    }

    bool start(std::uint16_t port, std::function<void(SOCKET)> script)
    {
        listenSocket = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
        if (listenSocket == INVALID_SOCKET)
            return false;
        int reuse = 1;
        setsockopt(listenSocket, SOL_SOCKET, SO_REUSEADDR, reinterpret_cast<const char*>(&reuse), sizeof(reuse));
        sockaddr_in address{};
        address.sin_family = AF_INET;
        address.sin_addr.s_addr = htonl(INADDR_ANY);
        address.sin_port = htons(port);
        if (bind(listenSocket, reinterpret_cast<sockaddr*>(&address), sizeof(address)) == SOCKET_ERROR ||
            listen(listenSocket, 1) == SOCKET_ERROR)
        {
            closeSocket(listenSocket);
            listenSocket = INVALID_SOCKET;
            return false;
        }
        worker = std::thread(
            [this, script = std::move(script)]
            {
                sockaddr_in remote{};
#ifdef _WIN32
                int length = sizeof(remote);
#else
                socklen_t length = sizeof(remote);
#endif
                SOCKET peer = accept(listenSocket, reinterpret_cast<sockaddr*>(&remote), &length);
                closeSocket(listenSocket);
                listenSocket = INVALID_SOCKET;
                if (peer == INVALID_SOCKET)
                    return;
                script(peer);
#ifdef _WIN32
                shutdown(peer, SD_BOTH);
#else
                shutdown(peer, SHUT_RDWR);
#endif
                closeSocket(peer);
            });
        return true;
    }

    void stop()
    {
        if (listenSocket != INVALID_SOCKET)
        {
            closeSocket(listenSocket);
            listenSocket = INVALID_SOCKET;
        }
        if (worker.joinable())
            worker.join();
    }
};

bool waitFor(LanSession& session, EventType expected, Event& result, const char* label = nullptr)
{
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds{3};
    while (std::chrono::steady_clock::now() < deadline)
    {
        if (auto event = session.poll())
        {
            if (event->type == EventType::Error && expected != EventType::Error)
            {
                std::cerr << "LAN error";
                if (label)
                    std::cerr << " during " << label;
                std::cerr << ": " << event->value << '\n';
                return false;
            }
            if (event->type == expected)
            {
                result = std::move(*event);
                return true;
            }
        }
        std::this_thread::sleep_for(std::chrono::milliseconds{10});
    }
    std::cerr << "Timed out waiting for LAN event";
    if (label)
        std::cerr << " during " << label;
    std::cerr << '\n';
    return false;
}

bool ensureNoEvent(LanSession& session, EventType unexpected, std::chrono::milliseconds duration)
{
    const auto deadline = std::chrono::steady_clock::now() + duration;
    while (std::chrono::steady_clock::now() < deadline)
    {
        if (auto event = session.poll(); event && event->type == unexpected)
        {
            std::cerr << "Unexpected LAN event: " << static_cast<int>(unexpected) << '\n';
            return false;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds{10});
    }
    return true;
}
} // namespace

int main()
{
    std::string gameName;
    std::uint16_t gamePort{};
    if (!chess::network::parseDiscoveryMessage(chess::network::discoveryMessage("Test game", 42420), gameName, gamePort) ||
        gameName != "Test game" || gamePort != 42420 ||
        chess::network::parseDiscoveryMessage("CHESSLAN_DISCOVERY\n99\n42420\nTest game", gameName, gamePort))
        return EXIT_FAILURE;

    LanDiscovery discovery;
    if (!discovery.host("Loopback Host", 29428))
        return EXIT_FAILURE;
    std::this_thread::sleep_for(std::chrono::milliseconds{1200});
    if (!discovery.hosts().empty())
        return EXIT_FAILURE;
    discovery.stop();

    std::string type;
    std::string value;
    if (!chess::network::parseMessage(chess::network::frameMessage("move_request", "e2e4"), type, value) ||
        type != "move_request" || value != "e2e4" ||
        chess::network::parseMessage("missing-newline", type, value))
        return EXIT_FAILURE;

    // Type-field length boundary: exactly 32 chars is accepted, 33 is rejected.
    const std::string boundaryType(32, 'a');
    const std::string overlongType(33, 'a');
    if (!chess::network::parseMessage(boundaryType + "\nvalue", type, value) || type != boundaryType || value != "value" ||
        chess::network::parseMessage(overlongType + "\nvalue", type, value))
        return EXIT_FAILURE;

    std::cerr << "Starting LAN loopback test\n";
    constexpr std::uint16_t port = 29429;
    LanSession host;
    LanSession guest;
    Event event{EventType::Error, {}};
    if (!host.host(port, true, 5, "Host Player"))
    {
        std::cerr << "Host setup failed\n";
        return EXIT_FAILURE;
    }
    if (!guest.join("127.0.0.1", port, "Guest Player"))
    {
        std::cerr << "Guest connection setup failed\n";
        return EXIT_FAILURE;
    }
    Event hostConnected{EventType::Error, {}};
    if (!waitFor(host, EventType::Connected, hostConnected, "host connected") || hostConnected.value != "A LAN player joined as black." ||
        !waitFor(guest, EventType::Config, event, "guest config") || event.value != "5" ||
        !waitFor(guest, EventType::PlayerName, event, "guest player name") || event.value != "white|Host Player" ||
        !waitFor(guest, EventType::Connected, event, "guest connected") || event.value != "Connected as black." ||
        !waitFor(host, EventType::PlayerName, event, "host player name") || event.value != "black|Guest Player")
        return EXIT_FAILURE;

    guest.sendMoveRequest("e7e5");
    if (!waitFor(host, EventType::MoveRequest, event, "first move request") || event.value != "e7e5")
        return EXIT_FAILURE;
    host.sendAcceptedMove(event.value);
    if (!waitFor(guest, EventType::MoveAccepted, event, "move accepted") || event.value != "e7e5")
        return EXIT_FAILURE;

    guest.sendMoveRequest("e2e5");
    if (!waitFor(host, EventType::MoveRequest, event, "illegal move request") || event.value != "e2e5")
        return EXIT_FAILURE;
    host.sendMoveRejected("Move rejected by host.");
    if (!waitFor(guest, EventType::MoveRejected, event, "move rejected") || event.value != "Move rejected by host.")
        return EXIT_FAILURE;

    host.sendClockSync("60000,59000,1,0");
    if (!waitFor(guest, EventType::ClockSync, event, "clock sync") || event.value != "60000,59000,1,0")
        return EXIT_FAILURE;

    guest.sendDrawOffer();
    if (!waitFor(host, EventType::DrawOffer, event, "draw offer"))
        return EXIT_FAILURE;
    host.sendDrawAccepted();
    if (!waitFor(guest, EventType::DrawAccepted, event, "draw accepted"))
        return EXIT_FAILURE;

    guest.sendRematchRequest();
    if (!waitFor(host, EventType::RematchRequest, event, "rematch request"))
        return EXIT_FAILURE;
    host.sendRematchAccepted();
    if (!waitFor(guest, EventType::RematchAccepted, event, "rematch accepted"))
        return EXIT_FAILURE;

    guest.sendResign();
    if (!waitFor(host, EventType::Resign, event, "resign"))
        return EXIT_FAILURE;
    host.close();
    if (!waitFor(guest, EventType::Disconnected, event, "guest disconnected after host close") || guest.active() ||
        !ensureNoEvent(guest, EventType::Disconnected, std::chrono::milliseconds{150}))
        return EXIT_FAILURE;
    guest.close();

    constexpr std::uint16_t reverseColorPort = 29430;
    LanSession blackHost;
    LanSession whiteGuest;
    if (!blackHost.host(reverseColorPort, false, 3) || !whiteGuest.join("127.0.0.1", reverseColorPort) ||
        !waitFor(blackHost, EventType::Connected, event, "black host connected") || event.value != "A LAN player joined as white." ||
        !waitFor(whiteGuest, EventType::Config, event, "white guest config") || event.value != "3" ||
        !waitFor(whiteGuest, EventType::Connected, event, "white guest connected") || event.value != "Connected as white.")
        return EXIT_FAILURE;
    blackHost.close();
    if (!waitFor(whiteGuest, EventType::Disconnected, event, "white guest disconnected") || whiteGuest.active())
        return EXIT_FAILURE;
    whiteGuest.close();

    constexpr std::uint16_t incompatiblePort = 29431;
    LanSession incompatibleGuest;
    ScriptedServer incompatibleServer;
    if (!incompatibleServer.start(
            incompatiblePort,
            [](SOCKET peer)
            {
                sendFrame(peer, chess::network::frameMessage("hello", "999"));
            }) ||
        !incompatibleGuest.join("127.0.0.1", incompatiblePort, "Guest Player") ||
        !waitFor(incompatibleGuest, EventType::Error, event, "incompatible protocol") || event.value != "Incompatible LAN protocol." ||
        incompatibleGuest.active() || !ensureNoEvent(incompatibleGuest, EventType::Disconnected, std::chrono::milliseconds{150}))
        return EXIT_FAILURE;
    incompatibleGuest.close();
    incompatibleServer.stop();

    constexpr std::uint16_t malformedPort = 29432;
    LanSession malformedGuest;
    ScriptedServer malformedServer;
    if (!malformedServer.start(
            malformedPort,
            [](SOCKET peer)
            {
                sendFrame(peer, chess::network::frameMessage("hello", std::to_string(chess::network::ProtocolVersion)));
                sendFrame(peer, chess::network::frameMessage("color", "white"));
                sendFrame(peer, chess::network::frameMessage("config", "2"));
                sendFrame(peer, chess::network::frameMessage("player", "black|Host Player"));
                std::this_thread::sleep_for(std::chrono::milliseconds{100});
                sendFrame(peer, "malformed-payload");
                std::this_thread::sleep_for(std::chrono::milliseconds{100});
            }) ||
        !malformedGuest.join("127.0.0.1", malformedPort, "Guest Player") ||
        !waitFor(malformedGuest, EventType::Config, event, "malformed guest config") || event.value != "2" ||
        !waitFor(malformedGuest, EventType::PlayerName, event, "malformed guest player") || event.value != "black|Host Player" ||
        !waitFor(malformedGuest, EventType::Connected, event, "malformed guest connected") || event.value != "Connected as white." ||
        !waitFor(malformedGuest, EventType::Error, event, "malformed payload error") || event.value != "Malformed LAN message." ||
        malformedGuest.active() || !ensureNoEvent(malformedGuest, EventType::Disconnected, std::chrono::milliseconds{150}))
        return EXIT_FAILURE;
    malformedGuest.close();
    malformedServer.stop();

    constexpr std::uint16_t unexpectedPort = 29433;
    LanSession unexpectedGuest;
    ScriptedServer unexpectedServer;
    if (!unexpectedServer.start(
            unexpectedPort,
            [](SOCKET peer)
            {
                sendFrame(peer, chess::network::frameMessage("hello", std::to_string(chess::network::ProtocolVersion)));
                sendFrame(peer, chess::network::frameMessage("color", "black"));
                sendFrame(peer, chess::network::frameMessage("config", "4"));
                sendFrame(peer, chess::network::frameMessage("player", "white|Host Player"));
                std::this_thread::sleep_for(std::chrono::milliseconds{100});
                sendFrame(peer, chess::network::frameMessage("bogus", "payload"));
                std::this_thread::sleep_for(std::chrono::milliseconds{100});
            }) ||
        !unexpectedGuest.join("127.0.0.1", unexpectedPort, "Guest Player") ||
        !waitFor(unexpectedGuest, EventType::Config, event, "unexpected guest config") || event.value != "4" ||
        !waitFor(unexpectedGuest, EventType::PlayerName, event, "unexpected guest player") || event.value != "white|Host Player" ||
        !waitFor(unexpectedGuest, EventType::Connected, event, "unexpected guest connected") || event.value != "Connected as black." ||
        !waitFor(unexpectedGuest, EventType::Error, event, "unexpected message error") || event.value != "Unexpected LAN message." ||
        unexpectedGuest.active() || !ensureNoEvent(unexpectedGuest, EventType::Disconnected, std::chrono::milliseconds{150}))
        return EXIT_FAILURE;
    unexpectedGuest.close();
    unexpectedServer.stop();

    // The following tests mirror the guest-side malformed/unexpected/oversized
    // coverage above, but target the host's receive loop with a raw, non-library
    // "guest" that can lie about frame sizes or drop mid-frame.
    constexpr std::uint16_t hostMalformedPort = 29434;
    LanSession hostMalformedHost;
    ScriptedClient hostMalformedClient;
    if (!hostMalformedHost.host(hostMalformedPort, true, 1, "Host Player") ||
        !hostMalformedClient.start(
            "127.0.0.1", hostMalformedPort,
            [](SOCKET peer)
            {
                for (int i = 0; i < 4; ++i)
                    if (!drainFrame(peer))
                        return;
                sendFrame(peer, "no-newline-garbage");
                std::this_thread::sleep_for(std::chrono::milliseconds{100});
            }) ||
        !waitFor(hostMalformedHost, EventType::Connected, event, "host malformed connected") ||
        !waitFor(hostMalformedHost, EventType::Error, event, "host malformed payload error") || event.value != "Malformed LAN message." ||
        hostMalformedHost.active() || !ensureNoEvent(hostMalformedHost, EventType::Disconnected, std::chrono::milliseconds{150}))
        return EXIT_FAILURE;
    hostMalformedClient.stop();
    hostMalformedHost.close();

    constexpr std::uint16_t hostUnexpectedPort = 29435;
    LanSession hostUnexpectedHost;
    ScriptedClient hostUnexpectedClient;
    if (!hostUnexpectedHost.host(hostUnexpectedPort, true, 1, "Host Player") ||
        !hostUnexpectedClient.start(
            "127.0.0.1", hostUnexpectedPort,
            [](SOCKET peer)
            {
                for (int i = 0; i < 4; ++i)
                    if (!drainFrame(peer))
                        return;
                sendFrame(peer, chess::network::frameMessage("bogus", "payload"));
                std::this_thread::sleep_for(std::chrono::milliseconds{100});
            }) ||
        !waitFor(hostUnexpectedHost, EventType::Connected, event, "host unexpected connected") ||
        !waitFor(hostUnexpectedHost, EventType::Error, event, "host unexpected message error") || event.value != "Unexpected LAN message." ||
        hostUnexpectedHost.active() || !ensureNoEvent(hostUnexpectedHost, EventType::Disconnected, std::chrono::milliseconds{150}))
        return EXIT_FAILURE;
    hostUnexpectedClient.stop();
    hostUnexpectedHost.close();

    // A peer that declares a payload far past the 64 KiB protocol limit must be
    // rejected from the length header alone, before any attempt to allocate or
    // read a body of that size.
    constexpr std::uint16_t oversizedPort = 29436;
    LanSession oversizedHost;
    ScriptedClient oversizedClient;
    if (!oversizedHost.host(oversizedPort, true, 1, "Host Player") ||
        !oversizedClient.start(
            "127.0.0.1", oversizedPort,
            [](SOCKET peer)
            {
                for (int i = 0; i < 4; ++i)
                    if (!drainFrame(peer))
                        return;
                sendFrameHeader(peer, 0x7fffffffu);
                std::this_thread::sleep_for(std::chrono::milliseconds{100});
            }) ||
        !waitFor(oversizedHost, EventType::Connected, event, "oversized frame connected") ||
        !waitFor(oversizedHost, EventType::Disconnected, event, "oversized frame disconnect") || oversizedHost.active())
        return EXIT_FAILURE;
    oversizedClient.stop();
    oversizedHost.close();

    // A connection that declares a frame body and then drops before sending all
    // of it (a TCP partial read) must disconnect cleanly rather than hang or crash.
    constexpr std::uint16_t truncatedPort = 29437;
    LanSession truncatedHost;
    ScriptedClient truncatedClient;
    if (!truncatedHost.host(truncatedPort, true, 1, "Host Player") ||
        !truncatedClient.start(
            "127.0.0.1", truncatedPort,
            [](SOCKET peer)
            {
                for (int i = 0; i < 4; ++i)
                    if (!drainFrame(peer))
                        return;
                sendFrameHeader(peer, 10);
                sendAll(peer, "abc", 3);
            }) ||
        !waitFor(truncatedHost, EventType::Connected, event, "truncated frame connected") ||
        !waitFor(truncatedHost, EventType::Disconnected, event, "truncated frame disconnect") || truncatedHost.active())
        return EXIT_FAILURE;
    truncatedClient.stop();
    truncatedHost.close();

    // A zero-length frame body is a well-formed frame but an empty payload, which
    // parseMessage must reject (no newline to split on) rather than mis-parse.
    constexpr std::uint16_t zeroLengthPort = 29438;
    LanSession zeroLengthHost;
    ScriptedClient zeroLengthClient;
    if (!zeroLengthHost.host(zeroLengthPort, true, 1, "Host Player") ||
        !zeroLengthClient.start(
            "127.0.0.1", zeroLengthPort,
            [](SOCKET peer)
            {
                for (int i = 0; i < 4; ++i)
                    if (!drainFrame(peer))
                        return;
                sendFrameHeader(peer, 0);
                std::this_thread::sleep_for(std::chrono::milliseconds{100});
            }) ||
        !waitFor(zeroLengthHost, EventType::Connected, event, "zero length connected") ||
        !waitFor(zeroLengthHost, EventType::Error, event, "zero length malformed") || event.value != "Malformed LAN message." ||
        zeroLengthHost.active() || !ensureNoEvent(zeroLengthHost, EventType::Disconnected, std::chrono::milliseconds{150}))
        return EXIT_FAILURE;
    zeroLengthClient.stop();
    zeroLengthHost.close();

    // A real guest hanging up mid-game (the most realistic "player quit or
    // crashed" scenario) must be noticed by the host via its own LanSession,
    // not just by a raw scripted peer.
    constexpr std::uint16_t guestDisconnectPort = 29439;
    LanSession guestDisconnectHost;
    LanSession guestDisconnectGuest;
    if (!guestDisconnectHost.host(guestDisconnectPort, true, 1, "Host Player") ||
        !guestDisconnectGuest.join("127.0.0.1", guestDisconnectPort, "Guest Player") ||
        !waitFor(guestDisconnectHost, EventType::Connected, event, "guest-disconnect host connected") ||
        !waitFor(guestDisconnectGuest, EventType::Config, event, "guest-disconnect guest config") ||
        !waitFor(guestDisconnectGuest, EventType::PlayerName, event, "guest-disconnect guest player name") ||
        !waitFor(guestDisconnectGuest, EventType::Connected, event, "guest-disconnect guest connected") ||
        !waitFor(guestDisconnectHost, EventType::PlayerName, event, "guest-disconnect host player name"))
        return EXIT_FAILURE;
    guestDisconnectGuest.sendMoveRequest("e7e5");
    if (!waitFor(guestDisconnectHost, EventType::MoveRequest, event, "guest-disconnect move request") || event.value != "e7e5")
        return EXIT_FAILURE;
    guestDisconnectHost.sendAcceptedMove(event.value);
    if (!waitFor(guestDisconnectGuest, EventType::MoveAccepted, event, "guest-disconnect move accepted") || event.value != "e7e5")
        return EXIT_FAILURE;
    guestDisconnectGuest.close();
    if (!waitFor(guestDisconnectHost, EventType::Disconnected, event, "host sees guest disconnect") || guestDisconnectHost.active() ||
        !ensureNoEvent(guestDisconnectHost, EventType::Disconnected, std::chrono::milliseconds{150}))
        return EXIT_FAILURE;
    guestDisconnectHost.close();

    // An abrupt disconnect with no data at all (process killed, not misbehaving)
    // is distinct from the malformed/unexpected-message cases above and must be
    // handled the same clean way.
    constexpr std::uint16_t hostAbruptPort = 29440;
    LanSession hostAbruptHost;
    ScriptedClient hostAbruptClient;
    if (!hostAbruptHost.host(hostAbruptPort, true, 1, "Host Player") ||
        !hostAbruptClient.start(
            "127.0.0.1", hostAbruptPort,
            [](SOCKET peer)
            {
                for (int i = 0; i < 4; ++i)
                    if (!drainFrame(peer))
                        return;
                // Disconnect immediately with no further data.
            }) ||
        !waitFor(hostAbruptHost, EventType::Connected, event, "host abrupt connected") ||
        !waitFor(hostAbruptHost, EventType::Disconnected, event, "host abrupt disconnect") || hostAbruptHost.active())
        return EXIT_FAILURE;
    hostAbruptClient.stop();
    hostAbruptHost.close();

    constexpr std::uint16_t guestAbruptPort = 29441;
    LanSession guestAbruptGuest;
    ScriptedServer guestAbruptServer;
    if (!guestAbruptServer.start(
            guestAbruptPort,
            [](SOCKET peer)
            {
                sendFrame(peer, chess::network::frameMessage("hello", std::to_string(chess::network::ProtocolVersion)));
                sendFrame(peer, chess::network::frameMessage("color", "white"));
                sendFrame(peer, chess::network::frameMessage("config", "1"));
                sendFrame(peer, chess::network::frameMessage("player", "black|Host Player"));
                drainFrame(peer); // the guest's "player" reply, completing the handshake
                // Disconnect immediately afterward with no gameplay messages.
            }) ||
        !guestAbruptGuest.join("127.0.0.1", guestAbruptPort, "Guest Player") ||
        !waitFor(guestAbruptGuest, EventType::Config, event, "guest abrupt config") || event.value != "1" ||
        !waitFor(guestAbruptGuest, EventType::PlayerName, event, "guest abrupt player") || event.value != "black|Host Player" ||
        !waitFor(guestAbruptGuest, EventType::Connected, event, "guest abrupt connected") || event.value != "Connected as white." ||
        !waitFor(guestAbruptGuest, EventType::Disconnected, event, "guest abrupt disconnect") || guestAbruptGuest.active())
        return EXIT_FAILURE;
    guestAbruptGuest.close();
    guestAbruptServer.stop();

    std::cout << "LAN loopback session test passed\n";
    return EXIT_SUCCESS;
}
