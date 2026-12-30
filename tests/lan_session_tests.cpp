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
    if (!discovery.host("Loopback Host", 42428))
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

    std::cerr << "Starting LAN loopback test\n";
    constexpr std::uint16_t port = 42429;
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

    constexpr std::uint16_t reverseColorPort = 42430;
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

    constexpr std::uint16_t incompatiblePort = 42431;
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

    constexpr std::uint16_t malformedPort = 42432;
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

    constexpr std::uint16_t unexpectedPort = 42433;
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

    std::cout << "LAN loopback session test passed\n";
    return EXIT_SUCCESS;
}
