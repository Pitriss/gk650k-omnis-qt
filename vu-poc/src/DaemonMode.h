#pragma once

namespace daemon_mode {

enum class Result { Child, ParentOk, Error };

// Call before starting threads or opening HID/audio connections. The daemon
// keeps the caller's working directory and desktop-session environment.
class Startup final {
public:
    Startup() = default;
    ~Startup();
    Startup(const Startup &) = delete;
    Startup &operator=(const Startup &) = delete;

    Result detach(const char *logPath);
    // Notify the original invocation only after application initialization.
    // Closing the channel without notification indicates startup failure.
    void ready();

private:
    int notifyFd_ = -1;
};

} // namespace daemon_mode
