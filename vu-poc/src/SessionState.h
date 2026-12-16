#pragma once

#include <atomic>
#include <condition_variable>
#include <mutex>
#include <string>
#include <thread>

namespace session {
enum class Mode { Normal, Vu, Blackout };
enum class Monitor { Unknown, On, Off };

// The only players allowed to activate the VU effect.
bool hasPlayingPlayer(const std::string &output);
Monitor parseMonitor(const std::string &output);
Mode selectMode(bool playing, Monitor monitor);
const char *modeName(Mode mode);

// Poll existing user-session tools, never on the RGB rendering thread.
class MonitorThread final {
public:
    MonitorThread();
    ~MonitorThread();
    MonitorThread(const MonitorThread &) = delete;
    MonitorThread &operator=(const MonitorThread &) = delete;
    Mode mode() const { return mode_.load(); }
private:
    void run();
    std::atomic<Mode> mode_{Mode::Normal};
    std::mutex mutex_;
    std::condition_variable wake_;
    bool stopping_ = false;
    std::thread worker_;
};
}
