#include "VuRenderer.h"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <stdexcept>

#define CHECK(x) do { if (!(x)) { std::fprintf(stderr, "FAIL line %d: %s\n", __LINE__, #x); return 1; } } while (0)

bool equal(const RgbSlot &a, const RgbSlot &b)
{
    return a.r == b.r && a.g == b.g && a.b == b.b;
}
bool vuSlot(std::size_t i)
{
    return (i >= 22 && i <= 31) || (i >= 43 && i <= 52) ||
           (i >= 64 && i <= 73) || (i >= 86 && i <= 95);
}
int main()
{
    using renderer::makeIdleFrame;
    using renderer::makeFrame;
    std::vector<RgbSlot> original(126);
    for (std::size_t i = 0; i < original.size(); ++i)
        original[i] = {static_cast<unsigned char>(i), 205, 103};
    original[0] = {255, 100, 0};
    original[1] = {};
    const RgbSlot white{51, 51, 51};
    const auto classic = makeIdleFrame(20);
    CHECK(classic.size() == 126);
    CHECK(std::all_of(classic.begin(), classic.end(), [&](auto c){return equal(c, white);}));
    const auto hybrid = makeIdleFrame(20, original);
    CHECK(hybrid.size() == 126);
    CHECK(equal(hybrid[0], RgbSlot{51, 20, 0}));
    CHECK(equal(hybrid[1], RgbSlot{}));
    unsigned count = 0;
    for (std::size_t i = 0; i < hybrid.size(); ++i) {
        if (vuSlot(i)) {
            ++count;
            CHECK(equal(hybrid[i], white));
        } else {
            const auto dim = [](unsigned n){return static_cast<unsigned char>((n*20+50)/100);};
            CHECK(equal(hybrid[i], RgbSlot{dim(original[i].r), dim(original[i].g), dim(original[i].b)}));
        }
    }
    CHECK(count == 40);
    const auto quiet = makeFrame(0, 0, 1, hybrid);
    CHECK(std::equal(quiet.begin(), quiet.end(), hybrid.begin(), equal));
    const auto leftFull = makeFrame(1, 0, 1, hybrid);
    CHECK(equal(leftFull[22], RgbSlot{0, 255, 0}));
    CHECK(equal(leftFull[31], RgbSlot{255, 0, 0}));
    CHECK(equal(leftFull[29], RgbSlot{255, 110, 0}));
    CHECK(equal(leftFull[64], white));
    const auto rightFull = makeFrame(0, 1, 1, hybrid);
    CHECK(equal(rightFull[64], RgbSlot{0, 255, 0}));
    CHECK(equal(rightFull[95], RgbSlot{255, 0, 0}));
    CHECK(equal(rightFull[22], white));
    // 1.5 segments: full first pair, half-colored second pair, others idle.
    const float partialAmplitude = static_cast<float>(std::pow(10., (-36.+30.*0.15)/20.));
    const auto partial = makeFrame(partialAmplitude, 0, 1, hybrid);
    CHECK(equal(partial[22], RgbSlot{0,255,0}));
    CHECK(equal(partial[23], RgbSlot{26,153,26}));
    CHECK(equal(partial[44], partial[23]));
    CHECK(equal(partial[24], white));
    for (const auto &frame : {leftFull, rightFull, partial})
        for (std::size_t i = 0; i < frame.size(); ++i)
            if (!vuSlot(i)) CHECK(equal(frame[i], hybrid[i]));
    const auto zero = makeIdleFrame(0, original);
    CHECK(std::all_of(zero.begin(), zero.end(), [](auto c){return equal(c, RgbSlot{});}));
    const auto max = makeIdleFrame(100, original);
    for (std::size_t i = 0; i < max.size(); ++i)
        CHECK(equal(max[i], vuSlot(i) ? RgbSlot{255,255,255} : original[i]));
    try { (void)makeIdleFrame(20, std::vector<RgbSlot>(125)); CHECK(false); }
    catch (const std::invalid_argument &) {}
    std::puts("vu-renderer: PASS");
}
