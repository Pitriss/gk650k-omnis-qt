#include "DaemonMode.h"

#include <cerrno>
#include <cstdio>
#include <fcntl.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

namespace daemon_mode {
namespace {
// Keep internal descriptors above stderr, even if the caller closed a
// standard descriptor. All internal descriptors are close-on-exec.
int aboveStdio(int fd)
{
    if (fd < 0 || fd > STDERR_FILENO) return fd;
    const int moved = fcntl(fd, F_DUPFD_CLOEXEC, STDERR_FILENO + 1);
    const int saved = errno;
    close(fd);
    errno = saved;
    return moved;
}

struct Fd {
    explicit Fd(int fd) : value(aboveStdio(fd)) {}
    ~Fd() { reset(); }
    Fd(const Fd &) = delete;
    Fd &operator=(const Fd &) = delete;
    void reset() { if (value >= 0) close(value); value = -1; }
    int release() { const int fd = value; value = -1; return fd; }
    int value;
};

bool waitForChild(pid_t pid)
{
    int status = 0;
    pid_t result;
    do { result = waitpid(pid, &status, 0); } while (result < 0 && errno == EINTR);
    return result == pid && WIFEXITED(status) && WEXITSTATUS(status) == 0;
}
}

Startup::~Startup()
{
    if (notifyFd_ >= 0) close(notifyFd_);
}

Result Startup::detach(const char *logPath)
{
    Fd nullFd(open("/dev/null", O_RDWR | O_CLOEXEC));
    if (nullFd.value < 0) {
        std::perror("Daemon: open /dev/null");
        return Result::Error;
    }
    Fd logFd(open(logPath, O_WRONLY | O_CREAT | O_APPEND | O_CLOEXEC | O_NOCTTY | O_NONBLOCK, 0600));
    if (logFd.value < 0) {
        std::fprintf(stderr, "Daemon: cannot open stderr log '%s': ", logPath);
        std::perror(nullptr);
        return Result::Error;
    }
    struct stat st{};
    if (fstat(logFd.value, &st) < 0 || !S_ISREG(st.st_mode)) {
        std::fprintf(stderr, "Daemon: stderr log must be a regular file: %s\n", logPath);
        return Result::Error;
    }
    int sockets[2];
    if (socketpair(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0, sockets) < 0) {
        std::perror("Daemon: socketpair");
        return Result::Error;
    }
    Fd parentFd(sockets[0]);
    Fd childFd(sockets[1]);
    if (parentFd.value < 0 || childFd.value < 0) {
        std::perror("Daemon: duplicate startup descriptor");
        return Result::Error;
    }

    std::fflush(nullptr);
    const pid_t pid = fork();
    if (pid < 0) {
        std::perror("Daemon: fork");
        return Result::Error;
    }
    if (pid > 0) {
        childFd.reset();
        const bool intermediateOk = waitForChild(pid);
        char status = 0;
        ssize_t count;
        do { count = read(parentFd.value, &status, 1); } while (count < 0 && errno == EINTR);
        if (intermediateOk && count == 1 && status == 'R') return Result::ParentOk;
        std::fprintf(stderr, "Daemon: startup failed; see '%s'.\n", logPath);
        return Result::Error;
    }

    parentFd.reset();
    if (dup2(logFd.value, STDERR_FILENO) < 0) {
        std::perror("Daemon: redirect stderr");
        _exit(1);
    }
    if (dup2(nullFd.value, STDIN_FILENO) < 0 || dup2(nullFd.value, STDOUT_FILENO) < 0) {
        std::perror("Daemon: redirect stdin/stdout");
        _exit(1);
    }
    if (setsid() < 0) {
        std::perror("Daemon: setsid");
        _exit(1);
    }
    // The final process is not a session leader and cannot accidentally
    // acquire a new controlling terminal. No service manager is needed.
    const pid_t finalPid = fork();
    if (finalPid < 0) {
        std::perror("Daemon: second fork");
        _exit(1);
    }
    if (finalPid > 0) _exit(0);

    notifyFd_ = childFd.release();
    return Result::Child;
}

void Startup::ready()
{
    if (notifyFd_ < 0) return;
    // A launcher that disappeared must not cause SIGPIPE in the daemon.
    const char status = 'R';
    ssize_t result;
    do { result = send(notifyFd_, &status, 1, MSG_NOSIGNAL); } while (result < 0 && errno == EINTR);
    close(notifyFd_);
    notifyFd_ = -1;
}

} // namespace daemon_mode
