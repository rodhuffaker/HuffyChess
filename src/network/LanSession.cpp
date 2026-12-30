#include "network/LanSession.hpp"

#include <algorithm>
#include <array>
#include <atomic>
#include <cstring>
#include <utility>

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <winsock2.h>
#include <ws2tcpip.h>
#else
#include <arpa/inet.h>
#include <netdb.h>
#include <sys/socket.h>
#include <unistd.h>
using SOCKET = int;
constexpr SOCKET INVALID_SOCKET = -1;
constexpr int SOCKET_ERROR = -1;
#endif

namespace chess::network
{
namespace
{
std::string playerField(std::string name)
{
    name.erase(std::remove_if(name.begin(), name.end(), [](unsigned char c) { return c == '\r' || c == '\n' || c == '|'; }), name.end());
    if (name.empty())
        return "Player";
    name.resize(std::min<std::size_t>(name.size(), 32));
    return name;
}
void closeSocket(SOCKET socket)
{
    if (socket != INVALID_SOCKET)
    {
#ifdef _WIN32
        closesocket(socket);
#else
        close(socket);
#endif
    }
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
bool receiveAll(SOCKET socket, char* data, std::size_t bytes)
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
bool sendFrame(SOCKET socket, const std::string& payload)
{
    if (payload.size() > 65536)
        return false;
    const auto bytes = htonl(static_cast<std::uint32_t>(payload.size()));
    return sendAll(socket, reinterpret_cast<const char*>(&bytes), sizeof(bytes)) &&
           sendAll(socket, payload.data(), payload.size());
}
bool receiveFrame(SOCKET socket, std::string& payload)
{
    std::uint32_t bytes{};
    if (!receiveAll(socket, reinterpret_cast<char*>(&bytes), sizeof(bytes)))
        return false;
    const auto size = ntohl(bytes);
    if (size > 65536)
        return false;
    payload.resize(size);
    return receiveAll(socket, payload.data(), size);
}
} // namespace

std::string frameMessage(const std::string& type, const std::string& value)
{
    return type + "\n" + value;
}
bool parseMessage(const std::string& payload, std::string& type, std::string& value)
{
    const auto split = payload.find('\n');
    if (split == std::string::npos || split == 0 || split > 32)
        return false;
    type = payload.substr(0, split);
    value = payload.substr(split + 1);
    return true;
}

struct LanSession::Impl
{
    SOCKET listenSocket{INVALID_SOCKET};
    SOCKET peerSocket{INVALID_SOCKET};
    std::thread worker;
    std::atomic_bool active{false};
    bool host{};
    bool hostPlaysWhite{true};
    int timePreset{};
    std::string playerName{"Player"};
    std::mutex sendMutex, eventMutex;
    std::queue<Event> events;
#ifdef _WIN32
    bool winsock{};
#endif
};

LanSession::LanSession() : impl_(std::make_unique<Impl>())
{
#ifdef _WIN32
    WSADATA data{};
    impl_->winsock = WSAStartup(MAKEWORD(2, 2), &data) == 0;
#endif
}
LanSession::~LanSession()
{
    close();
#ifdef _WIN32
    if (impl_->winsock)
        WSACleanup();
#endif
}
void LanSession::push(EventType type, std::string value)
{
    std::lock_guard lock(impl_->eventMutex);
    impl_->events.push({type, std::move(value)});
}
LanSession::SendResult LanSession::sendMessage(bool allowHost,
                                               bool allowGuest,
                                               const std::string& type,
                                               const std::string& value)
{
    if (!impl_->active || impl_->peerSocket == INVALID_SOCKET)
        return SendResult::Blocked;
    if ((impl_->host && !allowHost) || (!impl_->host && !allowGuest))
        return SendResult::Blocked;
    std::lock_guard lock(impl_->sendMutex);
    if (sendFrame(impl_->peerSocket, frameMessage(type, value)))
        return SendResult::Sent;
    impl_->active = false;
    return SendResult::Failed;
}
bool LanSession::host(std::uint16_t port, bool hostPlaysWhite, int timePreset, std::string playerName)
{
    close();
    impl_->host = true;
    impl_->hostPlaysWhite = hostPlaysWhite;
    impl_->timePreset = timePreset;
    impl_->playerName = playerField(std::move(playerName));
    impl_->listenSocket = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    if (impl_->listenSocket == INVALID_SOCKET)
    {
        push(EventType::Error, "Could not create LAN socket.");
        return false;
    }
    int reuse = 1;
    setsockopt(impl_->listenSocket, SOL_SOCKET, SO_REUSEADDR, reinterpret_cast<const char*>(&reuse), sizeof(reuse));
    sockaddr_in address{};
    address.sin_family = AF_INET;
    address.sin_addr.s_addr = htonl(INADDR_ANY);
    address.sin_port = htons(port);
    if (bind(impl_->listenSocket, reinterpret_cast<sockaddr*>(&address), sizeof(address)) == SOCKET_ERROR ||
        listen(impl_->listenSocket, 1) == SOCKET_ERROR)
    {
        closeSocket(impl_->listenSocket);
        impl_->listenSocket = INVALID_SOCKET;
        push(EventType::Error, "Could not listen on LAN port " + std::to_string(port) + ".");
        return false;
    }
    impl_->active = true;
    impl_->worker = std::thread(
        [this]
        {
            sockaddr_in remote{};
#ifdef _WIN32
            int length = sizeof(remote);
#else
            socklen_t length = sizeof(remote);
#endif
            auto peer = accept(impl_->listenSocket, reinterpret_cast<sockaddr*>(&remote), &length);
            if (peer == INVALID_SOCKET)
            {
                if (impl_->active)
                {
                    impl_->active = false;
                    push(EventType::Error, "LAN connection failed.");
                }
                return;
            }
            impl_->peerSocket = peer;
            const auto guestColor = impl_->hostPlaysWhite ? "black" : "white";
            const auto hostColor = impl_->hostPlaysWhite ? "white" : "black";
            if (!sendFrame(peer, frameMessage("hello", std::to_string(ProtocolVersion))) ||
                !sendFrame(peer, frameMessage("color", guestColor)) ||
                !sendFrame(peer, frameMessage("config", std::to_string(impl_->timePreset))) ||
                !sendFrame(peer, frameMessage("player", std::string(hostColor) + "|" + impl_->playerName)))
            {
                impl_->active = false;
                push(EventType::Disconnected);
                return;
            }
            push(EventType::Connected, "A LAN player joined as " + std::string(guestColor) + ".");
            std::string payload, type, value;
            while (impl_->active && receiveFrame(peer, payload))
            {
                if (!parseMessage(payload, type, value))
                {
                    impl_->active = false;
                    push(EventType::Error, "Malformed LAN message.");
                    break;
                }
                if (type == "move_request")
                    push(EventType::MoveRequest, value);
                else if (type == "player")
                    push(EventType::PlayerName, value);
                else if (type == "draw_offer")
                    push(EventType::DrawOffer);
                else if (type == "draw_accepted")
                    push(EventType::DrawAccepted);
                else if (type == "rematch_request")
                    push(EventType::RematchRequest);
                else if (type == "rematch_accepted")
                    push(EventType::RematchAccepted);
                else if (type == "resign")
                    push(EventType::Resign);
                else
                {
                    impl_->active = false;
                    push(EventType::Error, "Unexpected LAN message.");
                    break;
                }
            }
            if (impl_->active)
            {
                impl_->active = false;
                push(EventType::Disconnected);
            }
        });
    return true;
}
bool LanSession::join(const std::string& address, std::uint16_t port, std::string playerName)
{
    close();
    impl_->host = false;
    impl_->playerName = playerField(std::move(playerName));
    auto peer = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    if (peer == INVALID_SOCKET)
    {
        push(EventType::Error, "Could not create LAN socket.");
        return false;
    }
    sockaddr_in target{};
    target.sin_family = AF_INET;
    target.sin_port = htons(port);
    if (inet_pton(AF_INET, address.c_str(), &target.sin_addr) != 1 ||
        connect(peer, reinterpret_cast<sockaddr*>(&target), sizeof(target)) == SOCKET_ERROR)
    {
        closeSocket(peer);
        push(EventType::Error, "Could not connect to " + address + ".");
        return false;
    }
    impl_->peerSocket = peer;
    impl_->active = true;
    impl_->worker = std::thread(
        [this]
        {
            std::string payload, type, value;
            if (!receiveFrame(impl_->peerSocket, payload) || !parseMessage(payload, type, value) || type != "hello" ||
                value != std::to_string(ProtocolVersion))
            {
                impl_->active = false;
                push(EventType::Error, "Incompatible LAN protocol.");
                return;
            }
            if (!receiveFrame(impl_->peerSocket, payload) || !parseMessage(payload, type, value) || type != "color" ||
                (value != "white" && value != "black"))
            {
                impl_->active = false;
                push(EventType::Error, "Invalid LAN welcome.");
                return;
            }
            const auto color = value;
            if (!receiveFrame(impl_->peerSocket, payload) || !parseMessage(payload, type, value) || type != "config")
            {
                impl_->active = false;
                push(EventType::Error, "Missing LAN game configuration.");
                return;
            }
            const auto config = value;
            if (!receiveFrame(impl_->peerSocket, payload) || !parseMessage(payload, type, value) || type != "player")
            {
                impl_->active = false;
                push(EventType::Error, "Missing LAN player information.");
                return;
            }
            push(EventType::Config, config);
            push(EventType::PlayerName, value);
            if (!sendFrame(impl_->peerSocket, frameMessage("player", color + "|" + impl_->playerName)))
            {
                impl_->active = false;
                push(EventType::Disconnected);
                return;
            }
            push(EventType::Connected, "Connected as " + color + ".");
            while (impl_->active && receiveFrame(impl_->peerSocket, payload))
            {
                if (!parseMessage(payload, type, value))
                {
                    impl_->active = false;
                    push(EventType::Error, "Malformed LAN message.");
                    break;
                }
                if (type == "move_accepted")
                    push(EventType::MoveAccepted, value);
                else if (type == "player")
                    push(EventType::PlayerName, value);
                else if (type == "move_rejected")
                    push(EventType::MoveRejected, value);
                else if (type == "clock_sync")
                    push(EventType::ClockSync, value);
                else if (type == "draw_offer")
                    push(EventType::DrawOffer);
                else if (type == "draw_accepted")
                    push(EventType::DrawAccepted);
                else if (type == "rematch_request")
                    push(EventType::RematchRequest);
                else if (type == "rematch_accepted")
                    push(EventType::RematchAccepted);
                else if (type == "resign")
                    push(EventType::Resign);
                else
                {
                    impl_->active = false;
                    push(EventType::Error, "Unexpected LAN message.");
                    break;
                }
            }
            if (impl_->active)
            {
                impl_->active = false;
                push(EventType::Disconnected);
            }
        });
    return true;
}
bool LanSession::active() const
{
    return impl_->active;
}
bool LanSession::isHost() const
{
    return impl_->host;
}
void LanSession::sendAcceptedMove(const std::string& uci)
{
    if (sendMessage(true, false, "move_accepted", uci) == SendResult::Failed)
        push(EventType::Disconnected);
}
void LanSession::sendMoveRejected(const std::string& reason)
{
    if (sendMessage(true, false, "move_rejected", reason) == SendResult::Failed)
        push(EventType::Disconnected);
}
void LanSession::sendMoveRequest(const std::string& uci)
{
    if (sendMessage(false, true, "move_request", uci) == SendResult::Failed)
        push(EventType::Disconnected);
}
void LanSession::sendResign()
{
    if (sendMessage(true, true, "resign") == SendResult::Failed)
        push(EventType::Disconnected);
}
void LanSession::sendClockSync(const std::string& state)
{
    if (sendMessage(true, false, "clock_sync", state) == SendResult::Failed)
        push(EventType::Disconnected);
}
void LanSession::sendDrawOffer()
{
    if (sendMessage(true, true, "draw_offer") == SendResult::Failed)
        push(EventType::Disconnected);
}
void LanSession::sendDrawAccepted()
{
    if (sendMessage(true, true, "draw_accepted") == SendResult::Failed)
        push(EventType::Disconnected);
}
void LanSession::sendRematchRequest()
{
    if (sendMessage(true, true, "rematch_request") == SendResult::Failed)
        push(EventType::Disconnected);
}
void LanSession::sendRematchAccepted()
{
    if (sendMessage(true, true, "rematch_accepted") == SendResult::Failed)
        push(EventType::Disconnected);
}
std::optional<Event> LanSession::poll()
{
    std::lock_guard lock(impl_->eventMutex);
    if (impl_->events.empty())
        return std::nullopt;
    auto event = std::move(impl_->events.front());
    impl_->events.pop();
    return event;
}
void LanSession::close()
{
    if (!impl_)
        return;
    const bool wasActive = impl_->active.exchange(false);
    if (impl_->peerSocket != INVALID_SOCKET)
    {
#ifdef _WIN32
        shutdown(impl_->peerSocket, SD_BOTH);
#else
        shutdown(impl_->peerSocket, SHUT_RDWR);
#endif
        closeSocket(impl_->peerSocket);
        impl_->peerSocket = INVALID_SOCKET;
    }
    if (impl_->listenSocket != INVALID_SOCKET)
    {
        closeSocket(impl_->listenSocket);
        impl_->listenSocket = INVALID_SOCKET;
    }
    if (impl_->worker.joinable())
        impl_->worker.join();
    if (wasActive)
        push(EventType::Disconnected);
}
} // namespace chess::network
