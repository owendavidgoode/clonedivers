#pragma once
#include <cmath>
#include <cstdint>

namespace seaf {
constexpr uint64_t shuttle_resource = 0x3EC790806D0B0540ull;
constexpr uint64_t cargo_resource = 0x75F7E96AF7DCD303ull;

// Both constructors run on the host game thread. Advance only for a cleared
// delivery, independently of the roster, firing and shootdown random streams.
inline bool next_approach(const float* pad, float (&transform)[16])
{
    for (int i = 0; i < 3; ++i)
        if (!std::isfinite(pad[i]) || std::abs(pad[i]) >= 99000.f) return false;

    // Golden angle in unsigned turns. Limit site jitter to 1/8 turn so that
    // even two different pads in one wave get well-separated headings.
    static uint32_t serial;
    const uint32_t site = uint32_t(int32_t(pad[0])) * 0x85ebca6bu ^
                          uint32_t(int32_t(pad[1])) * 0xc2b2ae35u;
    const uint32_t phase = ++serial * 0x61c88647u + (site >> 3);
    const float angle = (phase >> 8) * (6.283185307f / 16777216.f);
    const float t = ((phase ^ site) & 0xffffu) / 65535.f;
    const float distance = 330.f + 60.f * t;
    const float height = 58.f + 14.f * t;
    const float fx = std::cos(angle), fy = std::sin(angle);
    // Stingray basis is right, forward, up, translation. Local +Y faces the pad.
    const float entry[16] = {
        fy, -fx, 0, 0, fx, fy, 0, 0, 0, 0, 1, 0,
        pad[0] - distance * fx, pad[1] - distance * fy, pad[2] + height, 1
    };
    for (int i = 0; i < 16; ++i) transform[i] = entry[i];
    return true;
}

// Smooth small course corrections over 90 ms. A hard turn or a diversion
// (dt == 0) must never interpolate through zero or retain a backwards nose.
inline bool flight_heading(float (&heading)[2], float x, float y, float dt)
{
    const float speed = std::sqrt(x*x + y*y);
    if (!std::isfinite(speed) || speed < 4.f) return false;
    x /= speed;
    y /= speed;
    if (dt > 0.f && x*heading[0] + y*heading[1] > .5f) {
        x = dt*x + .09f*heading[0];
        y = dt*y + .09f*heading[1];
        const float length = std::sqrt(x*x + y*y);
        x /= length;
        y /= length;
    }
    heading[0] = x;
    heading[1] = y;
    return true;
}
}
