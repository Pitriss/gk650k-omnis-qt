#include "SessionState.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <cctype>
#include <cstdio>
#include <sstream>
#include <sys/wait.h>

namespace session {
namespace {
std::string normalized(std::string value)
{
    auto space = [](unsigned char c) { return std::isspace(c) != 0; };
    value.erase(value.begin(), std::find_if_not(value.begin(), value.end(), space));
    value.erase(std::find_if_not(value.rbegin(), value.rend(), space).base(), value.end());
    std::transform(value.begin(), value.end(), value.begin(), [](unsigned char c) {
        return static_cast<char>(std::tolower(c));
    });
    return value;
}

struct CommandResult { bool ok = false; std::string output; };
CommandResult runCommand(const char *command)
{
    // Commands are fixed strings, no user input enters the shell. GNU timeout
    // bounds the time spent on an unresponsive player or X server. Limit retained
    // output, but drain the pipe so the child can finish normally.
    CommandResult result;
    FILE *pipe = popen(command, "r");
    if (!pipe) return result;
    std::array<char, 4096> buffer{};
    constexpr std::size_t maxOutput = 64 * 1024;
    bool overflow = false;
    while (const std::size_t size = std::fread(buffer.data(), 1, buffer.size(), pipe)) {
        if (result.output.size() + size <= maxOutput && !overflow)
            result.output.append(buffer.data(), size);
        else
            overflow = true;
    }
    const bool readOk = !std::ferror(pipe);
    const int status = pclose(pipe);
    result.ok = readOk && !overflow && status != -1 && WIFEXITED(status) && WEXITSTATUS(status) == 0;
    return result;
}
}

bool hasPlayingPlayer(const std::string &output)
{
    std::istringstream lines(output);
    std::string line;
    while (std::getline(lines, line)) {
        const auto colon = line.rfind(':');
        if (colon == std::string::npos) continue;
        const auto name = normalized(line.substr(0, colon));
        const auto status = normalized(line.substr(colon + 1));
        if (status == "playing" &&
            (name == "spotify" || name == "brave" || name == "strawberry"))
            return true;
    }
    return false;
}

Monitor parseMonitor(const std::string &output)
{
    std::istringstream lines(output);
    std::string line;
    bool disabled = false;
    Monitor level = Monitor::Unknown;
    while (std::getline(lines, line)) {
        line = normalized(line);
        if (line == "dpms is disabled") disabled = true;
        else if (line == "monitor is on") level = Monitor::On;
        else if (line == "monitor is off" || line == "monitor is standby" ||
                 line == "monitor is suspend" || line == "monitor is in standby" ||
                 line == "monitor is in suspend") level = Monitor::Off;
    }
    return disabled ? Monitor::On : level;
}

Mode selectMode(bool playing, Monitor monitor)
{
    if (playing) return Mode::Vu;
    return monitor == Monitor::Off ? Mode::Blackout : Mode::Normal;
}

const char *modeName(Mode mode)
{
    switch (mode) {
    case Mode::Normal: return "NORMAL";
    case Mode::Vu: return "VU";
    case Mode::Blackout: return "BLACKOUT";
    }
    return "UNKNOWN";
}

MonitorThread::MonitorThread() : worker_(&MonitorThread::run, this) {}
MonitorThread::~MonitorThread()
{
    {
        std::lock_guard<std::mutex> lock(mutex_);
        stopping_ = true;
    }
    wake_.notify_all();
    worker_.join();
}

void MonitorThread::run()
{
    bool warnedPlayers = false;
    bool warnedMonitor = false;
    for (;;) {
        {
            std::lock_guard<std::mutex> lock(mutex_);
            if (stopping_) return;
        }
        const auto players = runCommand(
            "LC_ALL=C timeout -k 0.2s 0.8s mpris-ctl --player active --player inactive info '%player_name: %play_status' 2>/dev/null");
        if (!players.ok && !warnedPlayers) {
            std::fprintf(stderr, "MPRIS: query failed; treating playback as inactive until a successful query.\n");
        }
        warnedPlayers = !players.ok;
        const bool playing = players.ok && hasPlayingPlayer(players.output);
        Monitor monitor = Monitor::Unknown;
        if (!playing) {
            const auto screen = runCommand("LC_ALL=C timeout -k 0.2s 0.8s xset q 2>/dev/null");
            if (screen.ok) monitor = parseMonitor(screen.output);
            if (monitor == Monitor::Unknown && !warnedMonitor) {
                std::fprintf(stderr, "DPMS: monitor state unavailable; preserving normal keyboard effect.\n");
            }
            warnedMonitor = monitor == Monitor::Unknown;
        }
        mode_.store(selectMode(playing, monitor));
        std::unique_lock<std::mutex> lock(mutex_);
        if (wake_.wait_for(lock, std::chrono::milliseconds(500), [this] { return stopping_; }))
            return;
    }
}
}
