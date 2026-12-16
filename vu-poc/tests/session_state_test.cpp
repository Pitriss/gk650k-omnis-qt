#include "SessionState.h"
#include <cstdlib>
#include <cstdio>

using namespace session;
#define CHECK(x) do { if (!(x)) { std::fprintf(stderr,"FAIL line %d: %s\n",__LINE__,#x); return 1; } } while (0)
int main() {
    CHECK(hasPlayingPlayer("Vivaldi: Stopped\nSpotify: Paused\nMozilla firefox-esr: Paused\nBrave: Paused\nStrawberry: Playing\n"));
    CHECK(hasPlayingPlayer("Spotify: Playing\n"));
    CHECK(hasPlayingPlayer("Brave: Playing\nSpotify: Paused\n"));
    CHECK(hasPlayingPlayer("  STRAWBERRY:  Playing\r\n"));
    CHECK(!hasPlayingPlayer("Vivaldi: Playing\nMozilla firefox-esr: Playing\nSpotify: Paused\nBrave: Stopped\n"));
    CHECK(!hasPlayingPlayer("NotSpotify: Playing\nStrawberry: NotPlaying\n"));
    CHECK(!hasPlayingPlayer(""));
    CHECK(parseMonitor("DPMS is Enabled\n  Monitor is On\n") == Monitor::On);
    CHECK(parseMonitor("DPMS is Enabled\n  Monitor is Off\n") == Monitor::Off);
    CHECK(parseMonitor("Monitor is in Standby\n") == Monitor::Off);
    CHECK(parseMonitor("Monitor is in Suspend\n") == Monitor::Off);
    CHECK(parseMonitor("DPMS is Disabled\n") == Monitor::On);
    CHECK(parseMonitor("Server does not have the DPMS Extension\n") == Monitor::Unknown);
    for (auto m : {Monitor::On, Monitor::Off, Monitor::Unknown}) CHECK(selectMode(true,m)==Mode::Vu);
    CHECK(selectMode(false,Monitor::On)==Mode::Normal);
    CHECK(selectMode(false,Monitor::Off)==Mode::Blackout);
    CHECK(selectMode(false,Monitor::Unknown)==Mode::Normal);
    std::puts("session-state: PASS");
}
