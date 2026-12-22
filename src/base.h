// Small things everything else uses: vectors, colours, random numbers, the clock.
#pragma once
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdint>

struct Vec2 {
    float x = 0, y = 0;
};
inline Vec2 operator+(Vec2 a, Vec2 b) { return {a.x + b.x, a.y + b.y}; }
inline Vec2 operator-(Vec2 a, Vec2 b) { return {a.x - b.x, a.y - b.y}; }
inline Vec2 operator*(Vec2 a, float s) { return {a.x * s, a.y * s}; }
inline float length(Vec2 a) { return std::sqrt(a.x * a.x + a.y * a.y); }

struct Color { // red, green and blue from 0 to 1
    float r = 0, g = 0, b = 0;
    float brightest() const { return std::max({r, g, b}); }
    float luminance() const { return .30f * r + .59f * g + .11f * b; }
};
inline Color operator+(Color a, Color b) { return {a.r + b.r, a.g + b.g, a.b + b.b}; }
inline Color operator*(Color a, float s) { return {a.r * s, a.g * s, a.b * s}; }

inline float mix(float a, float b, float t) { return a + (b - a) * t; }
inline Color mix(Color a, Color b, float t) { return {mix(a.r, b.r, t), mix(a.g, b.g, t), mix(a.b, b.b, t)}; }
inline float clamp01(float v) { return std::clamp(v, 0.f, 1.f); }

/// Moves a value towards its goal, equally fast at any frame rate.
inline float approach(float value, float goal, float speed, float dt) {
    return mix(value, goal, 1 - std::exp(-speed * dt));
}

struct Box { // in character cells
    int x = 0, y = 0, w = 0, h = 0;
    int right() const { return x + w; }
    int bottom() const { return y + h; }
    bool empty() const { return w <= 0 || h <= 0; }
    bool contains(Vec2 p) const { return p.x >= x && p.x < right() && p.y >= y && p.y < bottom(); }
    bool operator==(const Box &) const = default;
};

/// A random number from 0 to 1 (xorshift: quick, and good enough for sparks).
inline float random01() {
    static uint32_t state = 0x9e3779b9;
    state ^= state << 13;
    state ^= state >> 17;
    state ^= state << 5;
    return float(state >> 8) / 16777216.f;
}

/// Always the same "random" number for the same place.
inline float noise(int a, int b = 0) {
    uint32_t h = uint32_t(a) * 374761393u + uint32_t(b) * 668265263u;
    h = (h ^ (h >> 13)) * 1274126177u;
    return float((h ^ (h >> 16)) & 0xffffff) / 16777216.f;
}

inline double unixTime() {
    using namespace std::chrono;
    return duration<double>(system_clock::now().time_since_epoch()).count();
}

inline constexpr float TAU = 6.2831853f;
inline constexpr Color INK{.96f, .93f, .88f}; // the colour of plain text
