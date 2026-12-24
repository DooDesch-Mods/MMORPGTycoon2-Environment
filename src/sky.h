// Time of day and weather as plain calculations, without the game.
#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <numbers>

namespace environment {
struct Color {
    float r = 0, g = 0, b = 0;
    Color operator*(float f) const { return {r * f, g * f, b * f}; }
    Color operator*(Color o) const { return {r * o.r, g * o.g, b * o.b}; }
    Color operator+(Color o) const { return {r + o.r, g + o.g, b + o.b}; }
};
inline float clamp01(float v) { return std::clamp(v, 0.f, 1.f); }
inline float mix(float a, float b, float t) { return a + (b - a) * t; }
inline Color mix(Color a, Color b, float t) { return a * (1 - t) + b * t; }
inline float smooth(float low, float high, float v) {
    const float t = clamp01((v - low) / (high - low));
    return t * t * (3 - 2 * t);
}

// The hour of the day at a point of the cycle, 0 is sunrise. A night can be shorter than a day.
inline float hour_at(double cycle, float night_share) {
    const float at = float(cycle - std::floor(cycle)), day = 1 - night_share;
    const float hour = at < day ? 6 + 12 * at / day : 18 + 12 * (at - day) / night_share;
    return hour >= 24 ? hour - 24 : hour;
}
inline double cycle_at(float hour, float night_share) {
    const float day = 1 - night_share, since = hour < 6 ? hour + 18 : hour - 6;
    return since < 12 ? since / 12 * day : day + (since - 12) / 12 * night_share;
}

enum class Kind : int { Clear, Cloudy, Rain, Storm, Snow, Fog, Wind, Count };
constexpr size_t kinds = size_t(Kind::Count);
constexpr std::array<const char*, kinds> kind_names{"Clear", "Cloudy", "Rain", "Thunderstorm", "Snow", "Fog", "Windy"};

struct Weather {
    float cover = 0, density = 0, rain = 0, snow = 0, fog = 0, storm = 0, wind = 0;
};
inline Weather weather_of(Kind kind) {
    switch (kind) {
    case Kind::Cloudy: return {0.75f, 0.60f, 0, 0, 0, 0, 0.35f};
    case Kind::Rain: return {0.90f, 0.75f, 0.75f, 0, 0.15f, 0, 0.45f};
    case Kind::Storm: return {1.00f, 0.95f, 1, 0, 0.20f, 1, 1};
    case Kind::Snow: return {0.85f, 0.55f, 0, 1, 0.20f, 0, 0.25f};
    case Kind::Fog: return {0.65f, 0.40f, 0, 0, 1, 0, 0.05f};
    case Kind::Wind: return {0.45f, 0.45f, 0, 0, 0, 0, 1};
    default: return {0.15f, 0.35f, 0, 0, 0, 0, 0.15f};
    }
}
inline void approach(float& value, float target, float step) { value += (target - value) * step; }
inline void approach(Weather& now, const Weather& target, float seconds) {
    const float step = 1 - std::exp(-seconds / 8);
    approach(now.cover, target.cover, step); approach(now.density, target.density, step); approach(now.rain, target.rain, step); approach(now.snow, target.snow, step);
    approach(now.fog, target.fog, step); approach(now.storm, target.storm, step); approach(now.wind, target.wind, step);
}

inline uint32_t scramble(uint32_t v) {
    v ^= v >> 16; v *= 0x7feb352du; v ^= v >> 15; v *= 0x846ca68bu; return v ^ (v >> 16);
}
// The same world has the same weather at the same time, also for every player of a shared session.
inline Kind forecast(uint32_t seed, int64_t period, const std::array<float, kinds>& frequency) {
    float sum = 0;
    for (const float f : frequency) sum += std::max(f, 0.f);
    if (sum <= 0) return Kind::Clear;
    float pick = float(scramble(seed ^ scramble(uint32_t(period) * 0x9e3779b9u)) >> 8) / float(1 << 24) * sum;
    for (size_t i = 0; i < kinds; ++i) {
        pick -= std::max(frequency[i], 0.f);
        if (pick < 0) return Kind(i);
    }
    return Kind::Clear;
}

// What the time of day and the weather do to the light that the player has set for a region.
struct Light {
    float height = 1;      // of the sun, -1 at midnight, 1 at noon
    float daylight = 1;
    float night = 0;
    Color sun{1, 1, 1}, ambient{1, 1, 1};           // factors for the light
    Color top{1, 1, 1}, horizon{1, 1, 1};           // factors for the sky, as shown on screen
    Color glow{0, 0, 0};                            // light of the low sun at the horizon, as shown on screen
};
inline Light light_at(float hour, const Weather& weather, float brightness) {
    Light l;
    l.height = std::sin((hour - 6) / 12 * std::numbers::pi_v<float>);
    l.daylight = smooth(-0.30f, 0.12f, l.height);
    l.night = 1 - l.daylight;
    const Color warm = mix({1.30f, 0.55f, 0.24f}, {1, 1, 1}, smooth(0.04f, 0.50f, l.height));
    const Color moon = Color{0.13f, 0.18f, 0.34f} * brightness;
    l.sun = warm * smooth(0.f, 0.12f, l.height) + moon * smooth(0.f, 0.15f, -l.height);
    const float dusk = smooth(-0.22f, 0.02f, l.height) * (1 - smooth(0.05f, 0.45f, l.height));
    l.ambient = mix(Color{0.18f, 0.24f, 0.44f} * brightness, {1, 1, 1}, l.daylight);
    // While the sun touches the horizon, neither sun nor moon shines. The sky lights the world alone.
    l.ambient = l.ambient * mix({1, 1, 1}, {2.70f, 2.00f, 2.20f}, dusk);
    l.top = mix({0.10f, 0.13f, 0.25f}, {1, 1, 1}, l.daylight);
    l.horizon = mix({0.15f, 0.19f, 0.32f}, {1, 1, 1}, l.daylight);
    l.glow = Color{0.42f, 0.17f, 0.04f} * dusk * (1 - 0.8f * weather.cover);
    // Clouds take sunlight and give some of it back from all sides.
    // At night they take less, so that the ground stays visible.
    const float dim = weather.cover * weather.density * (0.45f + 0.55f * l.daylight);
    l.sun = l.sun * (1 - 0.72f * dim * (0.45f + 0.55f * std::max({weather.rain, weather.snow, weather.fog})));
    l.ambient = l.ambient * mix({1, 1, 1}, {0.84f, 0.89f, 0.97f}, dim) * (1 - 0.18f * weather.storm);
    const Color grey = mix({1, 1, 1}, {0.74f, 0.78f, 0.83f}, dim);
    l.top = l.top * grey * (1 - 0.30f * weather.storm);
    l.horizon = l.horizon * grey * (1 - 0.25f * weather.storm);
    return l;
}
// The direction to the sun, or to the moon at night. At noon it is the direction that the player has set.
inline std::array<float, 3> direction_at(float hour, const float* noon) {
    const float height = std::sin((hour - 6) / 12 * std::numbers::pi_v<float>);
    const float length = std::max(std::sqrt(noon[0] * noon[0] + noon[1] * noon[1] + noon[2] * noon[2]), 0.001f);
    const float highest = std::clamp(noon[1] / length, 0.35f, 0.96f);
    const float middle = height >= 0 ? 12.f : hour < 12 ? 0.f : 24.f;
    const float turn = (hour - middle) / 6 * 1.15f, start = std::atan2(noon[2], noon[0]);
    const float up = std::max(0.17f, std::sin(std::asin(highest) * std::pow(std::abs(height), 0.8f)));
    const float side = std::sqrt(1 - up * up);
    return {std::cos(start + turn) * side, up, std::sin(start + turn) * side};
}

// How long the ground stays wet or white.
struct Ground {
    float wet = 0, puddles = 0, snow = 0;
    void settle(const Weather& w) { wet = clamp01(w.rain * 1.4f); puddles = w.rain; snow = w.snow; }
    void step(const Weather& w, float seconds, float daylight) {
        const auto toward = [&](float& value, float target, float rise, float fall) {
            value += std::clamp(target - value, -seconds / fall, seconds / rise);
        };
        const float dry = 1.4f - 0.6f * daylight;
        toward(wet, std::max(clamp01(w.rain * 1.4f), snow * 0.35f), 12, 70 * dry);
        toward(puddles, w.rain, 45, 110 * dry);
        toward(snow, w.rain > 0.1f ? 0 : w.snow, 40, 60);
    }
};

// A cloud that the player has made.
struct Cloud {
    Kind kind = Kind::Rain;
    float x = 0, z = 0, radius = 45, age = 0, life = 90, fade = 8;
    float strength() const { return clamp01(age / 4) * clamp01((life - age) / fade); }
    bool leaving() const { return fade < 8; }
    void end() {
        if (leaving()) return;
        const float left = clamp01((life - age) / fade);
        fade = 2;
        life = age + fade * left;
    }
    float at(float px, float pz) const { return strength() * (1 - smooth(radius * 0.75f, radius * 1.1f, std::hypot(px - x, pz - z))); }
};

// How visitors feel about the weather where they stand.
struct Mood {
    float pace = 1;       // factor of the walking speed
    float scenery = 0;    // change of the need for nice places, points per second
    float company = 0;    // change of the need for company, points per second
};
inline Mood mood_of(const Weather& w, float night, bool sunny_spot, bool weather_on) {
    Mood m;
    m.pace = (1 + 0.18f * w.rain + 0.12f * w.storm) * (1 - 0.25f * w.snow) * (1 - 0.10f * w.fog);
    m.scenery = -0.10f * w.rain - 0.15f * w.storm + 0.10f * w.snow + (sunny_spot ? 0.60f : 0.f);
    if (weather_on && w.rain < 0.1f && w.snow < 0.1f && w.fog < 0.3f) m.scenery += 0.04f;
    m.company = -0.12f * w.rain - 0.12f * w.storm - 0.05f * night;
    return m;
}
}
