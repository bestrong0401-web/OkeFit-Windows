// Shared DSP helpers (plain C++17, no JUCE dependency)
#pragma once
#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <complex>
#include <vector>

namespace tc {
constexpr double kPi = 3.14159265358979323846;
inline float clampf(float v, float lo, float hi) { return std::max(lo, std::min(hi, v)); }
inline float flush(float v) { return (std::abs(v) < 1.0e-15f || !std::isfinite(v)) ? 0.0f : v; }
struct Coeffs { float b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0; };
struct State {
    float z1 = 0, z2 = 0;
    float run(const Coeffs& c, float x) {
        const float y = c.b0 * x + z1;
        z1 = flush(c.b1 * x - c.a1 * y + z2);
        z2 = flush(c.b2 * x - c.a2 * y);
        return y;
    }
};

enum class Shape { Peak, LowShelf, HighShelf, HighPass, LowPass, Notch, BandPass };

// RBJ audio EQ cookbook
inline Coeffs design(Shape shape, double fs, double f, double q, double gainDb) {
    f = std::max(10.0, std::min(f, fs * 0.47));
    q = std::max(0.1, q);
    const double w = 2.0 * kPi * f / fs, c = std::cos(w), al = std::sin(w) / (2.0 * q);
    const double A = std::pow(10.0, gainDb / 40.0), sq = 2.0 * std::sqrt(A) * al;
    double b0 = 1, b1 = 0, b2 = 0, a0 = 1, a1 = 0, a2 = 0;
    switch (shape) {
        case Shape::Peak:      b0 = 1 + al * A; b1 = -2 * c; b2 = 1 - al * A; a0 = 1 + al / A; a1 = -2 * c; a2 = 1 - al / A; break;
        case Shape::LowShelf:  b0 = A * ((A + 1) - (A - 1) * c + sq); b1 = 2 * A * ((A - 1) - (A + 1) * c); b2 = A * ((A + 1) - (A - 1) * c - sq);
                               a0 = (A + 1) + (A - 1) * c + sq; a1 = -2 * ((A - 1) + (A + 1) * c); a2 = (A + 1) + (A - 1) * c - sq; break;
        case Shape::HighShelf: b0 = A * ((A + 1) + (A - 1) * c + sq); b1 = -2 * A * ((A - 1) + (A + 1) * c); b2 = A * ((A + 1) + (A - 1) * c - sq);
                               a0 = (A + 1) - (A - 1) * c + sq; a1 = 2 * ((A - 1) - (A + 1) * c); a2 = (A + 1) - (A - 1) * c - sq; break;
        case Shape::HighPass:  b0 = (1 + c) / 2; b1 = -(1 + c); b2 = b0; a0 = 1 + al; a1 = -2 * c; a2 = 1 - al; break;
        case Shape::LowPass:   b0 = (1 - c) / 2; b1 = 1 - c; b2 = b0; a0 = 1 + al; a1 = -2 * c; a2 = 1 - al; break;
        case Shape::Notch:     b0 = 1; b1 = -2 * c; b2 = 1; a0 = 1 + al; a1 = -2 * c; a2 = 1 - al; break;
        case Shape::BandPass:  b0 = al; b1 = 0; b2 = -al; a0 = 1 + al; a1 = -2 * c; a2 = 1 - al; break;
    }
    return { float(b0 / a0), float(b1 / a0), float(b2 / a0), float(a1 / a0), float(a2 / a0) };
}

// Lock-free sample tap for the on-screen analyzer
struct Tap {
    static constexpr int kSize = 16384;
    std::array<std::atomic<float>, kSize> data {};
    std::atomic<int> write { 0 };
    void push(float v) { const int w = write.load(std::memory_order_relaxed); data[size_t(w)].store(v, std::memory_order_relaxed); write.store((w + 1) % kSize, std::memory_order_release); }
    // returns `bins` log spaced levels (dBFS) between 20 Hz and 20 kHz
    std::vector<float> spectrum(double fs, int bins) const {
        std::vector<std::complex<float>> a(kSize);
        const int w = write.load(std::memory_order_acquire);
        for (int i = 0; i < kSize; ++i)
            a[size_t(i)] = data[size_t((w + i) % kSize)].load(std::memory_order_relaxed) * float(0.5 - 0.5 * std::cos(2 * kPi * i / (kSize - 1)));
        for (int i = 1, j = 0; i < kSize; ++i) { int bit = kSize >> 1; for (; j & bit; bit >>= 1) j ^= bit; j ^= bit; if (i < j) std::swap(a[size_t(i)], a[size_t(j)]); }
        for (int len = 2; len <= kSize; len <<= 1) {
            const auto step = std::polar(1.0f, float(-2 * kPi / len));
            for (int i = 0; i < kSize; i += len) { std::complex<float> t(1, 0); for (int j = 0; j < len / 2; ++j) { const auto u = a[size_t(i + j)], v = a[size_t(i + j + len / 2)] * t; a[size_t(i + j)] = u + v; a[size_t(i + j + len / 2)] = u - v; t *= step; } }
        }
        std::vector<float> out(static_cast<size_t>(bins), -120.0f);
        for (int b = 0; b < bins; ++b) {
            const double lo = 20.0 * std::pow(1000.0, double(b) / bins), hi = 20.0 * std::pow(1000.0, double(b + 1) / bins);
            const int i0 = std::max(1, std::min(kSize / 2 - 1, int(std::floor(lo * kSize / fs))));
            const int i1 = std::max(i0, std::min(kSize / 2 - 1, int(std::ceil(hi * kSize / fs)) - 1));
            float m = 0; for (int i = i0; i <= i1; ++i) m = std::max(m, std::abs(a[size_t(i)]));
            if (i1 - i0 < 1) { // narrow (low-frequency) band: interpolate between FFT bins instead of stair-stepping
                const double p = std::sqrt(lo * hi) * kSize / fs; const int k = std::max(1, std::min(kSize / 2 - 2, int(std::floor(p))));
                const float fr = float(std::min(1.0, std::max(0.0, p - k)));
                m = std::abs(a[size_t(k)]) * (1 - fr) + std::abs(a[size_t(k + 1)]) * fr;
            }
            out[size_t(b)] = 20.0f * std::log10(m * 4.0f / kSize + 1.0e-6f);
        }
        return out;
    }
};

// Envelope follower on signal power
struct Follower {
    float v = 0, up = 1, down = 1;
    void set(double fs, double attack, double release) { up = float(1.0 - std::exp(-1.0 / (attack * fs))); down = float(1.0 - std::exp(-1.0 / (release * fs))); }
    float run(float x) { v = flush(v + (x > v ? up : down) * (x - v)); return v; }
};
inline float powerDb(float p) { return 10.0f * std::log10(p + 1.0e-12f); }
}
