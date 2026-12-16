#include "KeyboardReader.h"
#include "DaemonMode.h"
#include "TransientRgbPreview.h"
#include "SessionState.h"
#include "VuRenderer.h"
extern "C" {
#include "vu.h"
}

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <cmath>
#include <cstring>
#include <thread>
#include <cstdint>
#include <cerrno>
#include <vector>
#include <utility>

namespace {
std::atomic<bool> running{true};
void handleSignal(int) { running.store(false); }
float sensitivity = 1.0f;
int targetFps = 30;
int idleBrightnessPercent = 50;
const char *statsFilePath = nullptr;
bool fullRgbFrames = false;
bool silent = false;
bool hybrid = false;
bool daemonEnabled = false;
const char *daemonLogPath = "./gk650k-vu-poc-daemon.log";
bool daemonLogSpecified = false;

void printUsage(FILE *out, const char *program)
{
    std::fprintf(out, "Usage: %s [--sensitivity FACTOR] [--fps 10..120] [--idle-brightness 0..100] [--stats-file FILE] [--rgb-full] [--silent] [--hybrid] [--daemon] [--daemon-log FILE]\n", program);
    std::fprintf(out, "  --sensitivity FACTOR  input gain, 0.25..8.0 (default 1.0)\n");
    std::fprintf(out, "  --fps RATE            target RGB refresh: 10..120 (default 30; sparse HID)\n");
    std::fprintf(out, "  --idle-brightness PCT brightness of inactive keys/background, 0..100%% (default 50%%)\n");
    std::fprintf(out, "  --stats-file FILE     append diagnostics to a file every 5 seconds (off by default)\n");
    std::fprintf(out, "  --rgb-full            disable sparse RGB updates for an A/B test\n");
    std::fprintf(out, "Automatic mode: Spotify/Brave/Strawberry Playing -> VU; otherwise X11 DPMS off -> black, on -> saved effect.\n");
    std::fprintf(out, "  --silent              suppress normal stdout; errors/warnings and explicit stats file remain\n");
    std::fprintf(out, "  --hybrid              read active Custom RGB bank at startup; dim non-VU keys\n");
    std::fprintf(out, "  --daemon              detach from the terminal; implies --silent (stop with SIGTERM)\n");
    std::fprintf(out, "  --daemon-log FILE     append daemon stderr (default ./gk650k-vu-poc-daemon.log)\n");
}
}

int main(int argc, char **argv)
{
    bool showHelp = false;
    for (int i = 1; i < argc; ++i) {
        if (std::strcmp(argv[i], "--help") == 0 || std::strcmp(argv[i], "-h") == 0) {
            showHelp = true;
            continue;
        }
        if (std::strcmp(argv[i], "--sensitivity") == 0 && i + 1 < argc) {
            char *end = nullptr;
            const float value = std::strtof(argv[++i], &end);
            if (!end || *end != '\0' || !std::isfinite(value) || value < 0.25f || value > 8.0f) {
                std::fprintf(stderr, "Invalid sensitivity: expected 0.25..8.0\n");
                return 2;
            }
            sensitivity = value;
            continue;
        }
        if (std::strcmp(argv[i], "--fps") == 0 && i + 1 < argc) {
            char *end = nullptr;
            const long value = std::strtol(argv[++i], &end, 10);
            if (!end || *end != '\0' ||
                (value < 10 || value > 120)) {
                std::fprintf(stderr, "Invalid FPS: expected integer 10..120\n");
                return 2;
            }
            targetFps = static_cast<int>(value);
            continue;
        }
        if (std::strcmp(argv[i], "--idle-brightness") == 0 && i + 1 < argc) {
            const char *arg = argv[++i];
            char *end = nullptr;
            errno = 0;
            const long value = std::strtol(arg, &end, 10);
            if (errno != 0 || end == arg || *end != '\0' || value < 0 || value > 100) {
                std::fprintf(stderr, "Invalid idle brightness: expected integer 0..100\n");
                return 2;
            }
            idleBrightnessPercent = static_cast<int>(value);
            continue;
        }
        if (std::strcmp(argv[i], "--silent") == 0) {
            silent = true;
            continue;
        }
        if (std::strcmp(argv[i], "--daemon") == 0) {
            daemonEnabled = true;
            silent = true;
            continue;
        }
        if (std::strcmp(argv[i], "--daemon-log") == 0 && i + 1 < argc) {
            daemonLogPath = argv[++i];
            if (!*daemonLogPath) {
                std::fprintf(stderr, "--daemon-log requires a nonempty path\n");
                return 2;
            }
            daemonLogSpecified = true;
            continue;
        }
        if (std::strcmp(argv[i], "--hybrid") == 0) {
            hybrid = true;
            continue;
        }
        if (std::strcmp(argv[i], "--rgb-full") == 0) {
            fullRgbFrames = true;
            continue;
        }
        if (std::strcmp(argv[i], "--stats-file") == 0 && i + 1 < argc) {
            statsFilePath = argv[++i];
            if (!*statsFilePath) {
                std::fprintf(stderr, "--stats-file requires a nonempty path\n");
                return 2;
            }
            continue;
        }
        std::fprintf(stderr, "Unknown argument: %s\n", argv[i]);
        printUsage(stderr, argv[0]);
        return 2;
    }

    if (showHelp) {
        printUsage(silent ? stderr : stdout, argv[0]);
        return 0;
    }

    if (daemonLogSpecified && !daemonEnabled) {
        std::fprintf(stderr, "--daemon-log requires --daemon\n");
        return 2;
    }

    // Fork before any HID/PulseAudio access or creation of worker threads.
    daemon_mode::Startup daemonStartup;
    if (daemonEnabled) {
        const auto result = daemonStartup.detach(daemonLogPath);
        if (result != daemon_mode::Result::Child)
            return result == daemon_mode::Result::ParentOk ? 0 : 1;
    }

    struct CloseFile {
        FILE *file = nullptr;
        ~CloseFile() { if (file) std::fclose(file); }
    } stats;
    if (statsFilePath) {
        if (std::strcmp(statsFilePath, "/dev/stdout") == 0 ||
            std::strcmp(statsFilePath, "/dev/stderr") == 0 ||
            std::strcmp(statsFilePath, "/dev/tty") == 0) {
            std::fprintf(stderr, "--stats-file must point to a regular log file\n");
            return 2;
        }
        stats.file = std::fopen(statsFilePath, "a");
        if (!stats.file) {
            std::perror("Cannot open stats file");
            return 2;
        }
        std::setvbuf(stats.file, nullptr, _IOLBF, 0);
    }

    std::signal(SIGINT, handleSignal);
    std::signal(SIGTERM, handleSignal);

    // Fail before reporting daemon readiness or sending any EVision command.
    // The correction is repeated before each newly opened HID session.
    std::string inputError;
    if (!prepareKeyboardInput(inputError)) {
        std::fprintf(stderr, "GK650K: %s\n", inputError.c_str());
        return 1;
    }
    std::vector<RgbSlot> originalColors;
    if (hybrid) {
        const auto keyboard = readKeyboardSnapshot();
        if (!keyboard.ok) {
            std::fprintf(stderr, "Hybrid: %s\n", keyboard.message.c_str());
            return 1;
        }
        if (keyboard.mode != 0x14 || keyboard.mapSize != 126) {
            std::fprintf(stderr, "Hybrid: requires active Custom RGB mode (0x14) with 126 slots; live hardware effects cannot be read back.\n");
            return 1;
        }
        auto bank = readKeyboardColorBank(keyboard);
        if (!bank.ok || bank.rgbSlots.size() != 126) {
            std::fprintf(stderr, "Hybrid: unable to read complete active RGB bank: %s\n", bank.message.c_str());
            return 1;
        }
        originalColors = std::move(bank.rgbSlots);
        if (!silent) std::printf("Hybrid: captured Custom bank %d at startup.\n", bank.bank);
    }
    const auto idleFrame = renderer::makeIdleFrame(idleBrightnessPercent, originalColors);
    if (!silent) {
        std::printf("PoC v0.5.10: %d target FPS; 10+10 paired segments; %s idle %d%%; partial tip; sensitivity %.2fx; 10ms audio.\n",
                    targetFps, hybrid ? "hybrid" : "white", idleBrightnessPercent, sensitivity);
        std::puts("Automatic mode: Spotify / Brave / Strawberry Playing takes priority over X11 DPMS.");
        std::puts("Ukonceni: Ctrl+C. END_DYNAMIC_COLORS obnovi ulozeny efekt.");
        std::fflush(stdout);
    }

    TransientRgbPreview preview;
    preview.setSparseUpdates(!fullRgbFrames);
    if (!silent) std::printf("RGB transfer: %s\n", fullRgbFrames ? "full 378 B" : "sparse dirty ranges");
    std::string error;
    session::MonitorThread sessionMonitor;
    session::Mode mode = session::Mode::Normal;
    if (!silent) {
        std::puts("Mode: NORMAL");
        std::fflush(stdout);
    }
    bool audioActive = false;
    int exitCode = 0;

    constexpr int sampleRate = 48000;
    const int updatesPerSecond = targetFps;
    constexpr int audioChunkMs = 10;
    const int samples = sampleRate * audioChunkMs / 1000;

    using Clock = std::chrono::steady_clock;
    const auto framePeriod = std::chrono::nanoseconds(1000000000LL / updatesPerSecond);
    constexpr auto statsPeriod = std::chrono::seconds(5);

    auto lastKeepalive = Clock::now();
    auto nextFrame = lastKeepalive;
    auto statsStarted = lastKeepalive;
    std::uint64_t sentFrames = 0;
    std::uint64_t rgbReportsAtLastStats = preview.rgbReportsSent();
    std::uint64_t droppedFrames = 0;
    std::uint64_t hidDurationTotalUs = 0;
    std::uint64_t hidDurationMaxUs = 0;
    std::uint64_t keepaliveCount = 0;
    std::uint64_t keepaliveTotalUs = 0;
    std::uint64_t keepaliveMaxUs = 0;
    std::uint64_t audioEmpty = 0;
    std::uint64_t loopCount = 0;
    std::uint64_t unchangedFrames = 0;
    float audioLevels[2] = {0.0f, 0.0f};
    float visualLevels[2] = {0.0f, 0.0f};
    auto lastRender = Clock::now();
    std::vector<RgbSlot> lastFrame = idleFrame;

    // Preserve the exact saved hardware effect in NORMAL. BLACKOUT uses a
    // volatile black frame and the existing keepalive, not persistent writes.
    const std::vector<RgbSlot> blackFrame(126, RgbSlot{});
    const auto resetStats = [&](Clock::time_point now) {
        sentFrames = 0;
        rgbReportsAtLastStats = preview.rgbReportsSent();
        droppedFrames = 0;
        hidDurationTotalUs = 0;
        hidDurationMaxUs = 0;
        keepaliveCount = 0;
        keepaliveTotalUs = 0;
        keepaliveMaxUs = 0;
        audioEmpty = 0;
        loopCount = 0;
        unchangedFrames = 0;
        statsStarted = now;
    };

    daemonStartup.ready();
    while (running.load()) {
        std::this_thread::sleep_until(nextFrame);
        if (!running.load()) break;

        const auto desired = sessionMonitor.mode();
        if (desired != mode) {
            if (mode == session::Mode::Vu && audioActive) {
                vu_stop();
                audioActive = false;
            }
            if (desired == session::Mode::Normal) {
                if (!preview.stop(error)) {
                    std::fprintf(stderr, "RGB stop: %s\n", error.c_str());
                    exitCode = 1;
                    break;
                }
            } else {
                if (desired == session::Mode::Vu) {
                    const int audioResult = vu_start(nullptr, "gk650k-vu-poc", nullptr,
                        "GK650K VU PoC", 2, sampleRate, samples);
                    if (audioResult != 0) {
                        std::fprintf(stderr, "Audio capture: %s\n", vu_error(audioResult));
                        exitCode = 1;
                        break;
                    }
                    audioActive = true;
                }
                const auto colors = desired == session::Mode::Blackout
                    ? blackFrame : idleFrame;
                if (preview.active()) {
                    if (!preview.update(colors, error)) {
                        std::fprintf(stderr, "RGB transition: %s\n", error.c_str());
                        exitCode = 1;
                        break;
                    }
                } else {
                    // Re-discover the exact vendor interface every time a
                    // preview is opened, never assume a stale hidraw number.
                    const auto keyboard = readKeyboardSnapshot();
                    if (!keyboard.ok) {
                        std::fprintf(stderr, "GK650K: %s\n", keyboard.message.c_str());
                        exitCode = 1;
                        break;
                    }
                    if (!preview.start(keyboard.devicePath, colors, error)) {
                        std::fprintf(stderr, "RGB start: %s\n", error.c_str());
                        exitCode = 1;
                        break;
                    }
                }
                lastFrame = colors;
            }
            mode = desired;
            audioLevels[0] = audioLevels[1] = 0.0f;
            visualLevels[0] = visualLevels[1] = 0.0f;
            lastRender = lastKeepalive = nextFrame = Clock::now();
            resetStats(lastRender);
            if (!silent) {
                std::printf("Mode: %s\n", session::modeName(mode));
                std::fflush(stdout);
            }
            if (stats.file) std::fprintf(stats.file, "Mode: %s\n", session::modeName(mode));
        }

        if (mode != session::Mode::Vu) {
            // No audio capture or rendering when idle. A black preview still
            // needs a heartbeat to keep the keyboard from reverting itself.
            if (mode == session::Mode::Blackout &&
                Clock::now() - lastKeepalive >= std::chrono::milliseconds(120)) {
                if (!preview.keepAlive(error)) {
                    std::fprintf(stderr, "RGB blackout keepalive: %s\n", error.c_str());
                    exitCode = 1;
                    break;
                }
                lastKeepalive = Clock::now();
            }
            nextFrame = Clock::now() + std::chrono::milliseconds(40);
            continue;
        }

        // Latest-frame-wins: never queue or replay frames whose deadlines passed
        // while the synchronous HID transaction was in progress.
        ++loopCount;
        const auto renderTime = Clock::now();
        const double elapsedSeconds = std::chrono::duration<double>(renderTime - lastRender).count();
        lastRender = renderTime;

        // Release per wall-clock time, not per number of actual HID writes.
        // There is no peak-hold: an upward audio change is immediate, while
        // decreasing levels decay smoothly even between audio samples.
        constexpr double releaseSeconds = 0.180;
        const float releaseFactor = static_cast<float>(
            std::exp(-std::max(0.0, elapsedSeconds) / releaseSeconds));
        for (float &level : visualLevels)
            level *= releaseFactor;

        if (vu_peak(audioLevels, 2) == 2) {
            for (int channel = 0; channel < 2; ++channel)
                visualLevels[channel] = std::max(visualLevels[channel], audioLevels[channel]);
        } else {
            ++audioEmpty;
        }

        // Consume the most recent visual state, without a queue of old frames.
        // Avoid retransmitting identical maps (including 1/16-step partial tips).
        auto nextColors = renderer::makeFrame(visualLevels[0], visualLevels[1], sensitivity, idleFrame);
        const bool changed = !std::equal(nextColors.begin(), nextColors.end(),
                                         lastFrame.begin(),
                                         [](const RgbSlot &a, const RgbSlot &b) {
                                             return a.r == b.r && a.g == b.g && a.b == b.b;
                                         });
        if (changed) {
            const auto hidStarted = Clock::now();
            if (!preview.update(nextColors, error)) {
                std::fprintf(stderr, "RGB update: %s\n", error.c_str());
                exitCode = 1;
                break;
            }
            const auto hidFinished = Clock::now();
            const auto hidUs = static_cast<std::uint64_t>(
                std::chrono::duration_cast<std::chrono::microseconds>(hidFinished - hidStarted).count());
            lastFrame = std::move(nextColors);
            ++sentFrames;
            hidDurationTotalUs += hidUs;
            hidDurationMaxUs = std::max(hidDurationMaxUs, hidUs);
        } else {
            ++unchangedFrames;
        }

        const auto now = Clock::now();
        if (now - lastKeepalive >= std::chrono::milliseconds(120)) {
            const auto keepaliveStarted = Clock::now();
            if (!preview.keepAlive(error)) {
                std::fprintf(stderr, "RGB keepalive: %s\n", error.c_str());
                exitCode = 1;
                break;
            }
            lastKeepalive = Clock::now();
            const auto elapsedUs = static_cast<std::uint64_t>(
                std::chrono::duration_cast<std::chrono::microseconds>(lastKeepalive - keepaliveStarted).count());
            ++keepaliveCount;
            keepaliveTotalUs += elapsedUs;
            keepaliveMaxUs = std::max(keepaliveMaxUs, elapsedUs);
        }

        // Advance from the scheduled timeline, but discard every deadline that
        // is already in the past. This prevents catch-up bursts after a slow HID write.
        nextFrame += framePeriod;
        const auto afterWork = Clock::now();
        while (nextFrame <= afterWork) {
            nextFrame += framePeriod;
            ++droppedFrames;
        }

        if (afterWork - statsStarted >= statsPeriod) {
            if (stats.file) {
                const double elapsed = std::chrono::duration<double>(afterWork - statsStarted).count();
                const double fps = elapsed > 0.0 ? static_cast<double>(sentFrames) / elapsed : 0.0;
                const double avgHidMs = sentFrames > 0
                    ? static_cast<double>(hidDurationTotalUs) / static_cast<double>(sentFrames) / 1000.0
                    : 0.0;
                const double avgKeepaliveMs = keepaliveCount > 0
                    ? static_cast<double>(keepaliveTotalUs) / static_cast<double>(keepaliveCount) / 1000.0
                    : 0.0;
                const auto rgbReports = preview.rgbReportsSent() - rgbReportsAtLastStats;
                std::fprintf(stats.file,
                    "VU stats: loops=%llu audio_empty=%llu unchanged=%llu sent=%llu dropped=%llu actual_fps=%.1f "
                    "hid_avg=%.2fms hid_max=%.2fms rgb_reports=%llu keepalive_count=%llu keepalive_avg=%.2fms keepalive_max=%.2fms\n",
                    static_cast<unsigned long long>(loopCount),
                    static_cast<unsigned long long>(audioEmpty),
                    static_cast<unsigned long long>(unchangedFrames),
                    static_cast<unsigned long long>(sentFrames),
                    static_cast<unsigned long long>(droppedFrames), fps,
                    avgHidMs, static_cast<double>(hidDurationMaxUs) / 1000.0,
                    static_cast<unsigned long long>(rgbReports),
                    static_cast<unsigned long long>(keepaliveCount),
                    avgKeepaliveMs, static_cast<double>(keepaliveMaxUs) / 1000.0);
            }
            resetStats(afterWork);
        }
    }

    if (audioActive) vu_stop();
    if (!preview.stop(error)) {
        std::fprintf(stderr, "VAROVANI: nepodarilo se ukoncit dynamicky RGB rezim: %s\n",
                     error.c_str());
        return 2;
    }
    if (!silent) std::puts("RGB preview ukonceno; ulozeny hardwarovy efekt obnoven.");
    return exitCode;
}
