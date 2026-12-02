// OKE FIT DSP: carves a pocket for the vocal (sidechain) inside the instrumental (main input).
// Plain C++17, zero latency: dynamic bell filters, gain driven by band-wise vocal/inst energy.
#pragma once
#include "Common.h"

namespace ok {
using namespace tc;

constexpr int kBands = 14, kZones = 5;
constexpr float kCenters[kBands] = { 140, 200, 280, 400, 560, 800, 1100, 1600, 2300, 3200, 4500, 6300, 9000, 12500 };
// zone 0 MUD (こもり) / 1 BODY (声の芯) / 2 PRESENCE (抜け) / 3 SIBILANCE (歯擦音) / 4 AIR (空気)
inline int zoneOf(float f) { return f < 400.0f ? 0 : f < 1500.0f ? 1 : f < 4500.0f ? 2 : f < 9000.0f ? 3 : 4; }
inline float smoothstep(float x, float a, float b) { const float t = clampf((x - a) / (b - a), 0.0f, 1.0f); return t * t * (3.0f - 2.0f * t); }

struct Settings {
    float pocket = 5, depth = 6, focus = 4, speed = 5, center = 5, mix = 10, output = 8; // knobs 0..10 (depth in dB 0..12)
    float zone[kZones] = { 6, 8, 10, 5, 3 };
    bool power = true, delta = false;
};

struct Engine {
    double fs = 48000.0;
    Coeffs detC[kBands];
    State vDet[kBands], iDet[kBands], vDet2[kBands], iDet2[kBands];
    float vEnv[kBands] {}, iEnv[kBands] {};
    float vTotEnv = 0, vUp = 1, vDown = 1, vTotDown = 1;
    float gain[kBands] {};      // smoothed cut in dB (<= 0)
    float hit[kBands] {};       // collision amount 0..1
    State mid[kBands], side[kBands];
    int phase = 0;
    Coeffs midC[kBands], sideC[kBands];
    float mixS = 1, outS = 1, delS = 0;
    bool first = true;
    // monitoring (read by the editor)
    Tap vocTap, instTap, outTap;
    std::atomic<float> meterCut[kBands] {}, meterHit[kBands] {}, meterVoc { -100.0f }, meterInst { -100.0f };

    void prepare(double sampleRate) {
        fs = sampleRate;
        for (int i = 0; i < kBands; ++i) detC[i] = design(Shape::BandPass, fs, kCenters[i], 1.7, 0);
        vUp = float(1.0 - std::exp(-1.0 / (0.005 * fs))); vDown = float(1.0 - std::exp(-1.0 / (0.08 * fs)));
        vTotDown = float(1.0 - std::exp(-1.0 / (0.12 * fs)));
        reset();
    }
    void reset() {
        for (int i = 0; i < kBands; ++i) { vDet[i] = iDet[i] = vDet2[i] = iDet2[i] = mid[i] = side[i] = State {}; vEnv[i] = iEnv[i] = 0; gain[i] = hit[i] = 0; midC[i] = sideC[i] = Coeffs {}; }
        vTotEnv = 0; phase = 0; first = true;
    }

    // l/r: instrumental in place. scL/scR: vocal (may be null)
    void process(float* l, float* r, int n, const Settings& s, const float* scL, const float* scR) {
        const float tMix = clampf(s.mix / 10.0f, 0, 1), tOut = std::pow(10.0f, (s.output - 8.0f) * 3.0f / 20.0f);
        if (first) { mixS = tMix; outS = tOut; first = false; }
        const float fast = float(1.0 - std::exp(-1.0 / (0.01 * fs)));
        const float tDel = s.delta ? 1.0f : 0.0f;
        const float q = 0.9f * std::pow(4.5f, clampf(s.focus, 0, 10) / 10.0f);
        const float aMs = 40.0f - 34.0f * clampf(s.speed, 0, 10) / 10.0f, rMs = 600.0f - 520.0f * clampf(s.speed, 0, 10) / 10.0f;
        constexpr int kStep = 16;
        const float ctl = float(kStep) / float(fs);
        const float ka = 1.0f - std::exp(-ctl / (aMs * 0.001f)), kr = 1.0f - std::exp(-ctl / (rMs * 0.001f));
        const float depth = clampf(s.depth, 0, 12), pocket = clampf(s.pocket, 0, 10) / 10.0f, centre = clampf(s.center, 0, 10) / 10.0f;
        for (int k = 0; k < n; ++k) {
            const float dl = l[k], dr = r[k];
            const float inst = 0.5f * (dl + dr), voc = scL ? 0.5f * (scL[k] + (scR ? scR[k] : scL[k])) : 0.0f;
            vocTap.push(voc); instTap.push(inst);
            vTotEnv += (voc * voc > vTotEnv ? vUp * 4.0f : vTotDown) * (voc * voc - vTotEnv); vTotEnv = flush(vTotEnv);
            for (int i = 0; i < kBands; ++i) {
                const float pv = vDet2[i].run(detC[i], vDet[i].run(detC[i], voc)), pi = iDet2[i].run(detC[i], iDet[i].run(detC[i], inst));
                vEnv[i] = flush(vEnv[i] + (pv * pv > vEnv[i] ? vUp : vDown) * (pv * pv - vEnv[i]));
                iEnv[i] = flush(iEnv[i] + (pi * pi > iEnv[i] ? vUp : vDown) * (pi * pi - iEnv[i]));
            }
            if (phase == 0) { // control rate
                const float vTotDb = powerDb(vTotEnv);
                const float gate = smoothstep(vTotDb, -60.0f, -48.0f) * (s.power ? 1.0f : 0.0f);
                for (int i = 0; i < kBands; ++i) {
                    const float vDb = powerDb(vEnv[i]), iDb = powerDb(iEnv[i]);
                    const float present = smoothstep(vDb - vTotDb, -26.0f, -10.0f);
                    const float masked = smoothstep(iDb - vDb, -12.0f, 3.0f);
                    hit[i] = gate * present * masked;
                    const float target = -depth * pocket * (clampf(s.zone[zoneOf(kCenters[i])], 0, 10) / 10.0f) * hit[i];
                    gain[i] += (target - gain[i]) * (target < gain[i] ? ka : kr);
                    midC[i] = design(Shape::Peak, fs, kCenters[i], q, gain[i]);
                    sideC[i] = design(Shape::Peak, fs, kCenters[i], q, gain[i] * (1.0f - centre));
                }
            }
            if (++phase >= kStep) phase = 0;
            float m = 0.5f * (dl + dr), sd = 0.5f * (dl - dr);
            for (int i = 0; i < kBands; ++i) { m = mid[i].run(midC[i], m); sd = side[i].run(sideC[i], sd); }
            const float wl = m + sd, wr = m - sd;
            mixS += (tMix - mixS) * fast; outS += (tOut - outS) * fast; delS += (tDel - delS) * fast;
            const float pl = dl + (wl - dl) * mixS, pr = dr + (wr - dr) * mixS;
            // delta listen: what was removed from the instrumental
            const float yl = pl + ((dl - pl) - pl) * delS, yr = pr + ((dr - pr) - pr) * delS;
            l[k] = yl * outS; r[k] = yr * outS;
            outTap.push(0.5f * (l[k] + r[k]));
        }
        for (int i = 0; i < kBands; ++i) { meterCut[i].store(gain[i], std::memory_order_relaxed); meterHit[i].store(hit[i], std::memory_order_relaxed); }
        meterVoc.store(powerDb(vTotEnv), std::memory_order_relaxed);
        float p = 0; for (int i = 0; i < kBands; ++i) p += iEnv[i];
        meterInst.store(powerDb(p), std::memory_order_relaxed);
    }
};

} // namespace ok
