#include "network/LanDiscovery.hpp"

#include <array>
#include <atomic>
#include <chrono>
#include <map>
#include <mutex>
#include <sstream>
#include <thread>

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <winsock2.h>
#include <ws2tcpip.h>
#else
#include <arpa/inet.h>
#include <sys/select.h>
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
constexpr auto AnnouncementInterval = std::chrono::seconds{1};
constexpr auto HostLifetime = std::chrono::seconds{4};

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
} // namespace

std::string discoveryMessage(const std::string& name, std::uint16_t gamePort)
{
    return "CHESSLAN_DISCOVERY\n" + std::to_string(DiscoveryProtocolVersion) + "\n" + std::to_string(gamePort) +
           "\n" + name;
}

bool parseDiscoveryMessage(const std::string& payload, std::string& name, std::uint16_t& gamePort)
{
    std::istringstream input(payload);
    std::string magic;
    std::string version;
    std::string port;
    if (!std::getline(input, magic) || !std::getline(input, version) || !std::getline(input, port) ||
        !std::getline(input, name) || magic != "CHESSLAN_DISCOVERY" || version != std::to_string(DiscoveryProtocolVersion) ||
        name.empty() || name.size() > 48)
        return false;
    try
    {
        const auto parsed = std::stoul(port);
        if (parsed == 0 || parsed > 65535 || port != std::to_string(parsed))
            return false;
        gamePort = static_cast<std::uint16_t>(parsed);
    }
    catch (...)
    {
        return false;
    }
    return true;
}

struct LanDiscovery::Impl
{
    SOCKET socket{INVALID_SOCKET};
    std::thread worker;
    std::atomic_bool active{false};
    bool advertising{};
    std::string name;
    std::uint16_t gamePort{};
    std::mutex configMutex;
    mutable std::mutex hostsMutex;
    std::map<std::string, std::pair<DiscoveredHost, std::chrono::steady_clock::time_point>> discovered;
#ifdef _WIN32
    bool winsock{};
#endif
};

LanDiscovery::LanDiscovery() : impl_(std::make_unique<Impl>())
{
#ifdef _WIN32
    WSADATA data{};
    impl_->winsock = WSAStartup(MAKEWORD(2, 2), &data) == 0;
#endif
}

LanDiscovery::~LanDiscovery()
{
    stop();
#ifdef _WIN32
    if (impl_->winsock)
        WSACleanup();
#endif
}

bool LanDiscovery::browse()
{
    stop();
    impl_->socket = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    if (impl_->socket == INVALID_SOCKET)
        return false;
    int reuse = 1;
    setsockopt(impl_->socket, SOL_SOCKET, SO_REUSEADDR, reinterpret_cast<const char*>(&reuse), sizeof(reuse));
    int broadcast = 1;
    setsockopt(impl_->socket, SOL_SOCKET, SO_BROADCAST, reinterpret_cast<const char*>(&broadcast), sizeof(broadcast));
    sockaddr_in bindAddress{};
    bindAddress.sin_family = AF_INET;
    bindAddress.sin_addr.s_addr = htonl(INADDR_ANY);
    bindAddress.sin_port = htons(DiscoveryPort);
    if (bind(impl_->socket, reinterpret_cast<sockaddr*>(&bindAddress), sizeof(bindAddress)) == SOCKET_ERROR)
    {
        closeSocket(impl_->socket);
        impl_->socket = INVALID_SOCKET;
        return false;
    }
    impl_->active = true;
    impl_->worker = std::thread(
        [this]
        {
            auto nextAnnouncement = std::chrono::steady_clock::now();
            while (impl_->active)
            {
                // Snapshot the socket once per iteration: `stop()` may concurrently
                // close it and reset it to INVALID_SOCKET from another thread, and
                // re-reading impl_->socket between FD_SET/select/FD_ISSET could see
                // that change mid-iteration, passing -1 into FD_ISSET (UB).
                const SOCKET currentSocket = impl_->socket;
                if (currentSocket == INVALID_SOCKET)
                    break;
                fd_set readable;
                FD_ZERO(&readable);
                FD_SET(currentSocket, &readable);
                timeval timeout{0, 200000};
                const auto ready = select(static_cast<int>(currentSocket + 1), &readable, nullptr, nullptr, &timeout);
                if (ready > 0 && FD_ISSET(currentSocket, &readable))
                {
                    std::array<char, 512> buffer{};
                    sockaddr_in sender{};
#ifdef _WIN32
                    int senderLength = sizeof(sender);
#else
                    socklen_t senderLength = sizeof(sender);
#endif
                    const int bytes = recvfrom(currentSocket,
                                               buffer.data(),
                                               static_cast<int>(buffer.size()),
                                               0,
                                               reinterpret_cast<sockaddr*>(&sender),
                                               &senderLength);
                    std::string name;
                    std::uint16_t port{};
                    if (bytes > 0 && parseDiscoveryMessage({buffer.data(), static_cast<std::size_t>(bytes)}, name, port))
                    {
                        bool isLocalAnnouncement = false;
                        {
                            std::lock_guard lock(impl_->configMutex);
                            isLocalAnnouncement = impl_->advertising && port == impl_->gamePort && name == impl_->name;
                        }
                        if (isLocalAnnouncement)
                            continue;
                        char address[INET_ADDRSTRLEN]{};
                        if (inet_ntop(AF_INET, &sender.sin_addr, address, sizeof(address)))
                        {
                            std::lock_guard lock(impl_->hostsMutex);
                            impl_->discovered[std::string(address) + ":" + std::to_string(port)] =
                                {{address, std::move(name), port}, std::chrono::steady_clock::now()};
                        }
                    }
                }
                const auto now = std::chrono::steady_clock::now();
                std::string announcedName;
                std::uint16_t announcedPort{};
                {
                    std::lock_guard lock(impl_->configMutex);
                    if (impl_->advertising && now >= nextAnnouncement)
                    {
                        announcedName = impl_->name;
                        announcedPort = impl_->gamePort;
                    }
                }
                if (!announcedName.empty())
                {
                    const auto message = discoveryMessage(announcedName, announcedPort);
                    sockaddr_in broadcastAddress{};
                    broadcastAddress.sin_family = AF_INET;
                    broadcastAddress.sin_addr.s_addr = htonl(INADDR_BROADCAST);
                    broadcastAddress.sin_port = htons(DiscoveryPort);
                    sendto(currentSocket,
                           message.data(),
                           static_cast<int>(message.size()),
                           0,
                           reinterpret_cast<const sockaddr*>(&broadcastAddress),
                           sizeof(broadcastAddress));
                    nextAnnouncement = now + AnnouncementInterval;
                }
            }
        });
    return true;
}

bool LanDiscovery::host(std::string name, std::uint16_t gamePort)
{
    if (name.empty())
        name = "Huffy Chess game";
    if (name.size() > 48 || gamePort == 0 || !browse())
        return false;
    {
        std::lock_guard lock(impl_->configMutex);
        impl_->name = std::move(name);
        impl_->gamePort = gamePort;
        impl_->advertising = true;
    }
    return true;
}

std::vector<DiscoveredHost> LanDiscovery::hosts() const
{
    std::vector<DiscoveredHost> result;
    const auto expiry = std::chrono::steady_clock::now() - HostLifetime;
    std::lock_guard lock(impl_->hostsMutex);
    for (auto it = impl_->discovered.begin(); it != impl_->discovered.end();)
        if (it->second.second < expiry)
            it = impl_->discovered.erase(it);
        else
        {
            result.push_back(it->second.first);
            ++it;
        }
    return result;
}

void LanDiscovery::stop()
{
    if (!impl_)
        return;
    impl_->active = false;
    if (impl_->socket != INVALID_SOCKET)
    {
        closeSocket(impl_->socket);
        impl_->socket = INVALID_SOCKET;
    }
    if (impl_->worker.joinable())
        impl_->worker.join();
    {
        std::lock_guard lock(impl_->configMutex);
        impl_->advertising = false;
    }
    std::lock_guard lock(impl_->hostsMutex);
    impl_->discovered.clear();
}

} // namespace chess::network
