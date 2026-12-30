#pragma once

#include <cstdint>
#include <memory>
#include <mutex>
#include <optional>
#include <queue>
#include <string>
#include <thread>

namespace chess::network
{

constexpr std::uint16_t DefaultPort = 42420;
constexpr std::uint32_t ProtocolVersion = 2;

enum class EventType
{
    Connected,
    Config,
    PlayerName,
    MoveRequest,
    MoveAccepted,
    MoveRejected,
    ClockSync,
    DrawOffer,
    DrawAccepted,
    RematchRequest,
    RematchAccepted,
    Resign,
    Disconnected,
    Error
};
struct Event
{
    EventType type;
    std::string value;
};

// A small, versioned, length-framed TCP session. The UI remains responsible for
// game mutation: the host validates requests and then broadcasts accepted moves.
class LanSession
{
public:
    LanSession();
    ~LanSession();
    LanSession(const LanSession&) = delete;
    LanSession& operator=(const LanSession&) = delete;

    bool host(std::uint16_t port = DefaultPort,
              bool hostPlaysWhite = true,
              int timePreset = 0,
              std::string playerName = "Player");
    bool join(const std::string& address, std::uint16_t port = DefaultPort, std::string playerName = "Player");
    [[nodiscard]] bool active() const;
    [[nodiscard]] bool isHost() const;
    void sendAcceptedMove(const std::string& uci);
    void sendMoveRejected(const std::string& reason);
    void sendMoveRequest(const std::string& uci);
    void sendResign();
    void sendClockSync(const std::string& state);
    void sendDrawOffer();
    void sendDrawAccepted();
    void sendRematchRequest();
    void sendRematchAccepted();
    [[nodiscard]] std::optional<Event> poll();
    void close();

private:
    struct Impl;
    enum class SendResult
    {
        Sent,
        Blocked,
        Failed
    };
    std::unique_ptr<Impl> impl_;
    void push(EventType type, std::string value = {});
    SendResult sendMessage(bool allowHost, bool allowGuest, const std::string& type, const std::string& value = {});
};

// Exposed for protocol-focused tests. Fields contain only ASCII protocol data.
std::string frameMessage(const std::string& type, const std::string& value = {});
bool parseMessage(const std::string& payload, std::string& type, std::string& value);

} // namespace chess::network
