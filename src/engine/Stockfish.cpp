#include "engine/Stockfish.hpp"

#include <algorithm>
#include <atomic>
#include <cctype>
#include <cstring>
#include <mutex>
#include <queue>
#include <sstream>
#include <thread>
#include <vector>

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#endif

namespace chess::engine
{
namespace
{
std::string trim(std::string value)
{
    value.erase(value.begin(), std::find_if(value.begin(), value.end(), [](unsigned char c) { return !std::isspace(c); }));
    value.erase(std::find_if(value.rbegin(), value.rend(), [](unsigned char c) { return !std::isspace(c); }).base(), value.end());
    return value;
}
} // namespace

struct Stockfish::Impl
{
    std::atomic_bool active{false};
    std::atomic_bool uciReady{false};
    std::atomic_bool ready{false};
    std::mutex mutex;
    std::queue<Analysis> analysis;
#ifdef _WIN32
    HANDLE process{};
    HANDLE input{};
    HANDLE output{};
    std::thread reader;
#endif
};

Stockfish::Stockfish(std::filesystem::path executable) : executable_(std::move(executable))
{
}

Stockfish::~Stockfish()
{
    stop();
}

bool Stockfish::available() const
{
    return !executable_.empty() && std::filesystem::is_regular_file(executable_);
}

void Stockfish::setExecutable(std::filesystem::path executable)
{
    if (executable != executable_)
        stop();
    executable_ = std::move(executable);
}

std::optional<Analysis> Stockfish::parseInfoLine(const std::string& line)
{
    std::istringstream input(line);
    std::string token;
    if (!(input >> token) || token != "info")
        return std::nullopt;
    Analysis result;
    bool useful = false;
    while (input >> token)
    {
        if (token == "depth")
        {
            if (input >> result.depth)
                useful = true;
        }
        else if (token == "score")
        {
            std::string kind;
            int score{};
            if (input >> kind >> score)
            {
                if (kind == "cp")
                    result.centipawns = score;
                else if (kind == "mate")
                    result.mateIn = score;
                useful = true;
            }
        }
        else if (token == "pv")
        {
            std::getline(input, result.principalVariation);
            result.principalVariation = trim(std::move(result.principalVariation));
            useful = true;
            break;
        }
    }
    return useful ? std::optional<Analysis>{std::move(result)} : std::nullopt;
}

bool Stockfish::start()
{
    if (running())
        return true;
    if (!available())
        return false;
#ifndef _WIN32
    return false;
#else
    auto impl = std::make_unique<Impl>();
    SECURITY_ATTRIBUTES attributes{sizeof(attributes), nullptr, TRUE};
    HANDLE childInput{}, parentInput{}, parentOutput{}, childOutput{};
    if (!CreatePipe(&childInput, &parentInput, &attributes, 0) || !SetHandleInformation(parentInput, HANDLE_FLAG_INHERIT, 0) ||
        !CreatePipe(&parentOutput, &childOutput, &attributes, 0) || !SetHandleInformation(parentOutput, HANDLE_FLAG_INHERIT, 0))
    {
        if (childInput) CloseHandle(childInput);
        if (parentInput) CloseHandle(parentInput);
        if (parentOutput) CloseHandle(parentOutput);
        if (childOutput) CloseHandle(childOutput);
        return false;
    }
    STARTUPINFOW startup{};
    startup.cb = sizeof(startup);
    startup.dwFlags = STARTF_USESTDHANDLES | STARTF_USESHOWWINDOW;
    startup.wShowWindow = SW_HIDE;
    startup.hStdInput = childInput;
    startup.hStdOutput = childOutput;
    startup.hStdError = childOutput;
    PROCESS_INFORMATION process{};
    std::wstring command = L"\"" + executable_.wstring() + L"\"";
    std::vector<wchar_t> commandBuffer(command.begin(), command.end());
    commandBuffer.push_back(L'\0');
    const bool launched = CreateProcessW(nullptr,
                                         commandBuffer.data(),
                                         nullptr,
                                         nullptr,
                                         TRUE,
                                         CREATE_NO_WINDOW,
                                         nullptr,
                                         executable_.parent_path().wstring().c_str(),
                                         &startup,
                                         &process) != 0;
    CloseHandle(childInput);
    CloseHandle(childOutput);
    if (!launched)
    {
        CloseHandle(parentInput);
        CloseHandle(parentOutput);
        return false;
    }
    CloseHandle(process.hThread);
    impl->process = process.hProcess;
    impl->input = parentInput;
    impl->output = parentOutput;
    impl->active = true;
    impl->reader = std::thread(
        [state = impl.get()]
        {
            std::string pending;
            char buffer[512];
            while (state->active)
            {
                DWORD available{};
                if (!PeekNamedPipe(state->output, nullptr, 0, nullptr, &available, nullptr))
                    break;
                if (!available)
                {
                    std::this_thread::sleep_for(std::chrono::milliseconds{5});
                    continue;
                }
                DWORD bytes{};
                const auto requested = std::min<DWORD>(available, sizeof(buffer));
                if (!ReadFile(state->output, buffer, requested, &bytes, nullptr) || !bytes)
                    break;
                pending.append(buffer, bytes);
                std::size_t newline{};
                while ((newline = pending.find('\n')) != std::string::npos)
                {
                    auto line = trim(pending.substr(0, newline));
                    pending.erase(0, newline + 1);
                    if (line == "uciok")
                        state->uciReady = true;
                    else if (line == "readyok")
                        state->ready = true;
                    if (auto result = Stockfish::parseInfoLine(line))
                    {
                        std::lock_guard lock(state->mutex);
                        state->analysis.push(std::move(*result));
                    }
                }
            }
        });
    impl_ = std::move(impl);
    const char* handshake = "uci\r\n";
    DWORD written{};
    if (!WriteFile(impl_->input, handshake, static_cast<DWORD>(std::strlen(handshake)), &written, nullptr))
    {
        stop();
        return false;
    }
    const auto uciDeadline = std::chrono::steady_clock::now() + std::chrono::seconds{5};
    while (impl_ && impl_->active && !impl_->uciReady && std::chrono::steady_clock::now() < uciDeadline)
        std::this_thread::sleep_for(std::chrono::milliseconds{5});
    if (!impl_ || !impl_->uciReady)
    {
        stop();
        return false;
    }
    const char* ready = "isready\r\n";
    if (!WriteFile(impl_->input, ready, static_cast<DWORD>(std::strlen(ready)), &written, nullptr))
    {
        stop();
        return false;
    }
    const auto readyDeadline = std::chrono::steady_clock::now() + std::chrono::seconds{10};
    while (impl_ && impl_->active && !impl_->ready && std::chrono::steady_clock::now() < readyDeadline)
        std::this_thread::sleep_for(std::chrono::milliseconds{5});
    if (!impl_ || !impl_->ready)
    {
        stop();
        return false;
    }
    // Stockfish 18 reports ready before its NNUE networks finish attaching on
    // some Windows systems. Give that short asynchronous initialization phase
    // time to finish before accepting the first search command.
    std::this_thread::sleep_for(std::chrono::milliseconds{800});
    return true;
#endif
}

void Stockfish::stop()
{
    if (!impl_)
        return;
#ifdef _WIN32
    if (impl_->input)
    {
        const char* quit = "stop\r\nquit\r\n";
        DWORD written{};
        WriteFile(impl_->input, quit, static_cast<DWORD>(std::strlen(quit)), &written, nullptr);
        CloseHandle(impl_->input);
        impl_->input = {};
    }
    impl_->active = false;
    if (impl_->process)
    {
        if (WaitForSingleObject(impl_->process, 350) == WAIT_TIMEOUT)
            TerminateProcess(impl_->process, 0);
        CloseHandle(impl_->process);
    }
    if (impl_->output)
        CloseHandle(impl_->output);
    if (impl_->reader.joinable())
        impl_->reader.join();
#endif
    impl_.reset();
    analyzing_ = false;
}

bool Stockfish::running() const
{
    return impl_ && impl_->active;
}

bool Stockfish::analyze(const std::string& fen)
{
    if (!running() || fen.empty())
        return false;
#ifdef _WIN32
    const auto send = [this](const std::string& command)
    {
        DWORD written{};
        return WriteFile(impl_->input, command.data(), static_cast<DWORD>(command.size()), &written, nullptr) != 0 &&
               written == command.size();
    };
    if (analyzing_ && !send("stop\r\n"))
        return false;
    // Wait for the new-game reset to finish before giving the engine its first
    // position. This is the normal UCI sequence and avoids racing the lazy
    // NNUE initialization on Windows.
    impl_->ready = false;
    if (!send("ucinewgame\r\n") || !send("isready\r\n"))
        return false;
    const auto readyDeadline = std::chrono::steady_clock::now() + std::chrono::seconds{10};
    while (impl_->active && !impl_->ready && std::chrono::steady_clock::now() < readyDeadline)
        std::this_thread::sleep_for(std::chrono::milliseconds{5});
    if (!impl_->active || !impl_->ready)
        return false;
    const std::string position = std::string{"position fen "} + fen + "\r\n";
    const bool sent = send(position) && send("go infinite\r\n");
    analyzing_ = sent;
    return sent;
#else
    return false;
#endif
}

bool Stockfish::analyzeDepth(const std::string& fen, int depth)
{
    if (!running() || fen.empty() || depth < 1)
        return false;
#ifdef _WIN32
    const auto send = [this](const std::string& command)
    {
        DWORD written{};
        return WriteFile(impl_->input, command.data(), static_cast<DWORD>(command.size()), &written, nullptr) != 0 &&
               written == command.size();
    };
    if (analyzing_ && !send("stop\r\n"))
        return false;
    // Ensure output belonging to a stopped search has drained before opening
    // the next bounded search, so the caller never attributes an old score to
    // a different position.
    impl_->ready = false;
    if (!send("isready\r\n"))
        return false;
    const auto readyDeadline = std::chrono::steady_clock::now() + std::chrono::seconds{5};
    while (impl_->active && !impl_->ready && std::chrono::steady_clock::now() < readyDeadline)
        std::this_thread::sleep_for(std::chrono::milliseconds{5});
    if (!impl_->active || !impl_->ready)
        return false;
    {
        std::lock_guard lock(impl_->mutex);
        std::queue<Analysis> empty;
        std::swap(impl_->analysis, empty);
    }
    const std::string position = std::string{"position fen "} + fen + "\r\n";
    const bool sent = send(position) && send("go depth " + std::to_string(depth) + "\r\n");
    analyzing_ = sent;
    return sent;
#else
    return false;
#endif
}

std::optional<Analysis> Stockfish::poll()
{
    if (!impl_)
        return std::nullopt;
    std::lock_guard lock(impl_->mutex);
    if (impl_->analysis.empty())
        return std::nullopt;
    auto latest = std::move(impl_->analysis.back());
    std::queue<Analysis> empty;
    std::swap(impl_->analysis, empty);
    return latest;
}

std::optional<std::filesystem::path> Stockfish::locate(const std::filesystem::path& configured)
{
    if (!configured.empty() && std::filesystem::is_regular_file(configured))
        return configured;
    return std::nullopt;
}
} // namespace chess::engine
