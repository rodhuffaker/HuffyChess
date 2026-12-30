#pragma once

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace chess::network
{

constexpr std::uint16_t DiscoveryPort = 42421;
constexpr std::uint32_t DiscoveryProtocolVersion = 1;

struct DiscoveredHost
{
    std::string address;
    std::string name;
    std::uint16_t port{};
};

// UDP broadcast discovery is deliberately separate from the TCP game session.
// Entries disappear automatically when their announcements stop arriving.
class LanDiscovery
{
public:
    LanDiscovery();
    ~LanDiscovery();
    LanDiscovery(const LanDiscovery&) = delete;
    LanDiscovery& operator=(const LanDiscovery&) = delete;

    bool browse();
    bool host(std::string name, std::uint16_t gamePort);
    [[nodiscard]] std::vector<DiscoveredHost> hosts() const;
    void stop();

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

std::string discoveryMessage(const std::string& name, std::uint16_t gamePort);
bool parseDiscoveryMessage(const std::string& payload, std::string& name, std::uint16_t& gamePort);

} // namespace chess::network
