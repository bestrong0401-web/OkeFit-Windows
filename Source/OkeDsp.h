// OKE FIT DSP: carves a pocket for the vocal (sidechain) inside the instrumental (main input).
// Plain C++17, zero latency: dynamic bell filters, gain driven by band-wise vocal/inst energy.
#pragma once
#include "Common.h"

namespace ok {
using namespace tc;

constexpr int kBands = 14;
constexpr float kCenters[kBands] = { 140, 200, 280, 400, 560, 800, 1100, 1600, 2300, 3200, 4500, 6300, 9000, 12500 };

inline float smoothstep(float x, float a, float b) { const float t = clampf((x - a) / (b - a), 0.0f, 1.0f); return t * t * (3.0f - 2.0f * t); }

struct Settings {
    // knobs 0..10 (depth in dB 0..12). pocket = sensitivity, natural = hold / glide / width
    float pocket = 6, depth = 6, focus = 4, natural = 6, center = 5, mix = 10, output = 8;
    float cap[kBands] = { 2, 4, 6, 8, 9, 10, 10, 10, 10, 9, 7, 5, 3, 2 }; // allowed cut per band, 0..10 (= 0..DEPTH)
    bool power = true, delta = false, comp = true;
    int deltaBand = -1; // -1: listen to everything removed, 0..13: only that band
};

struct Engine {
    double fs = 48000.0;
    Coeffs detC[kBands];
    State vDet[kBands], iDet[kBands], vDet2[kBands], iDet2[kBands];
    float vEnv[kBands] {}, iEnv[kBands] {};
    float vTotEnv = 0, vUp = 1, vDown = 1, iDown = 1, vTotDown = 1;
    float gain[kBands] {};      // smoothed cut in dB (<= 0)
    float hit[kBands] {};       // collision amount 0..1 (after hold)
    float holdT[kBands] {};     // seconds of hold left
    State mid[kBands], side[kBands], sMid, sSide;
    int phase = 0;
    Coeffs midC[kBands], sideC[kBands];
    float mixS = 1, outS = 1, delS = 0, mkS = 1, mkDb = 0;
    bool first = true;
    float W[kBands][kBands] {}, kernelQ = -1;   // how much of a 1 dB cut at band j is seen at the centre of band i
    // monitoring (read by the editor)
    Tap vocTap, instTap, outTap;
    std::atomic<float> meterCut[kBands] {}, meterHit[kBands] {}, meterVoc { -100.0f }, meterInst { -100.0f }, meterMakeup { 0.0f };

    void prepare(double sampleRate) {
        fs = sampleRate;
        for (int i = 0; i < kBands; ++i) detC[i] = design(Shape::BandPass, fs, kCenters[i], 1.7, 0);
        vUp = float(1.0 - std::exp(-1.0 / (0.005 * fs))); vDown = float(1.0 - std::exp(-1.0 / (0.03 * fs))); iDown = float(1.0 - std::exp(-1.0 / (0.08 * fs)));
        vTotDown = float(1.0 - std::exp(-1.0 / (0.04 * fs)));
        reset();
    }
    void reset() {
        for (int i = 0; i < kBands; ++i) { vDet[i] = iDet[i] = vDet2[i] = iDet2[i] = mid[i] = side[i] = State {}; vEnv[i] = iEnv[i] = 0; gain[i] = hit[i] = holdT[i] = 0; midC[i] = sideC[i] = Coeffs {}; }
        sMid = sSide = State {};
        vTotEnv = 0; phase = 0; mkDb = 0; mkS = 1; first = true;
    }

    void buildKernel(float q) {
        kernelQ = q;
        for (int j = 0; j < kBands; ++j) {
            const Coeffs c = design(Shape::Peak, fs, kCenters[j], q, 1.0);
            for (int i = 0; i < kBands; ++i) {
                const double w = 2.0 * kPi * std::min<double>(kCenters[i], fs * 0.47) / fs;
                const std::complex<double> z1 = std::polar(1.0, -w), z2 = std::polar(1.0, -2.0 * w);
                const std::complex<double> h = (double(c.b0) + double(c.b1) * z1 + double(c.b2) * z2) / (1.0 + double(c.a1) * z1 + double(c.a2) * z2);
                W[i][j] = float(20.0 * std::log10(std::max(1e-6, std::abs(h))));
            }
        }
    }

    // l/r: instrumental in place. scL/scR: vocal (may be null)
    void process(float* l, float* r, int n, const Settings& s, const float* scL, const float* scR) {
        const float tMix = clampf(s.mix / 10.0f, 0, 1), tOut = std::pow(10.0f, (s.output - 8.0f) * 3.0f / 20.0f);
        if (first) { mixS = tMix; outS = tOut; first = false; }
        const float fast = float(1.0 - std::exp(-1.0 / (0.01 * fs)));
        const float tDel = s.delta ? 1.0f : 0.0f;
        const float nat = clampf(s.natural, 0, 10) / 10.0f;
        const float q = std::max(0.45f, 0.9f * std::pow(4.5f, clampf(s.focus, 0, 10) / 10.0f) * (1.0f - 0.4f * nat)); // natural = wider, shallower
        const float aMs = 20.0f + 160.0f * nat, rMs = 120.0f + 500.0f * nat, holdSec = (40.0f + 450.0f * nat) * 0.001f;
        if (std::abs(q - kernelQ) > 1e-4f) buildKernel(q);
        constexpr int kStep = 16;
        const float ctl = float(kStep) / float(fs);
        const float ka = 1.0f - std::exp(-ctl / (aMs * 0.001f)), kr = 1.0f - std::exp(-ctl / (rMs * 0.001f)), kmk = 1.0f - std::exp(-ctl / 0.3f);
        const float depth = clampf(s.depth, 0, 12), pocket = clampf(s.pocket, 0, 10), centre = clampf(s.center, 0, 10) / 10.0f;
        const float pk = smoothstep(pocket, 0.0f, 2.0f), off = (pocket - 5.0f) * 2.4f;
        const int sb = s.deltaBand >= 0 && s.deltaBand < kBands ? s.deltaBand : -1;
        for (int k = 0; k < n; ++k) {
            const float dl = l[k], dr = r[k];
            const float inst = 0.5f * (dl + dr), voc = scL ? 0.5f * (scL[k] + (scR ? scR[k] : scL[k])) : 0.0f;
            vocTap.push(voc); instTap.push(inst);
            vTotEnv += (voc * voc > vTotEnv ? vUp * 4.0f : vTotDown) * (voc * voc - vTotEnv); vTotEnv = flush(vTotEnv);
            for (int i = 0; i < kBands; ++i) {
                const float pv = vDet2[i].run(detC[i], vDet[i].run(detC[i], voc)), pi = iDet2[i].run(detC[i], iDet[i].run(detC[i], inst));
                vEnv[i] = flush(vEnv[i] + (pv * pv > vEnv[i] ? vUp : vDown) * (pv * pv - vEnv[i]));
                iEnv[i] = flush(iEnv[i] + (pi * pi > iEnv[i] ? vUp : iDown) * (pi * pi - iEnv[i]));
            }
            if (phase == 0) { // control rate
                const float vTotDb = powerDb(vTotEnv);
                const float gate = smoothstep(vTotDb, -60.0f, -48.0f) * (s.power ? 1.0f : 0.0f);
                float wSum = 0, wCut = 0, tgt[kBands];
                for (int i = 0; i < kBands; ++i) {
                    const float vDb = powerDb(vEnv[i]), iDb = powerDb(iEnv[i]);
                    const float present = smoothstep(vDb - vTotDb, -30.0f, -14.0f);
                    const float masked = smoothstep(iDb - vDb + off, -20.0f, -4.0f);
                    const float raw = gate * present * masked * pk;
                    if (raw >= hit[i]) { hit[i] = raw; holdT[i] = holdSec; }          // keep the cut through breaths and word gaps
                    else if (holdT[i] > 0) holdT[i] -= ctl;
                    else hit[i] = raw;
                    tgt[i] = depth * (clampf(s.cap[i], 0, 10) / 10.0f) * hit[i];     // wanted cut at this band (positive dB)
                }
                for (int i = 0; i < kBands; ++i) {
                    // neighbouring bells overlap: scale this one so the summed curve stays near the wanted cut instead of piling up
                    float seen = 0; for (int j = 0; j < kBands; ++j) seen += W[i][j] * tgt[j];
                    const float target = tgt[i] > 1e-4f ? -tgt[i] * std::min(1.0f, tgt[i] / seen) : 0.0f;
                    gain[i] += (target - gain[i]) * (target < gain[i] ? ka : kr);
                    midC[i] = design(Shape::Peak, fs, kCenters[i], q, gain[i]);
                    sideC[i] = design(Shape::Peak, fs, kCenters[i], q, gain[i] * (1.0f - centre));
                    wSum += iEnv[i]; wCut += iEnv[i] * gain[i];
                }
                const float avg = wSum > 1e-12f ? wCut / wSum : 0.0f; // energy-weighted cut = how much quieter the inst got
                mkDb += ((s.comp ? clampf(-0.45f * avg, 0.0f, 2.5f) : 0.0f) - mkDb) * kmk;
            }
            if (++phase >= kStep) phase = 0;
            float m = 0.5f * (dl + dr), sd = 0.5f * (dl - dr);
            float ms = m, ss = sd;
            if (sb >= 0) { ms = sMid.run(midC[sb], ms); ss = sSide.run(sideC[sb], ss); }
            for (int i = 0; i < kBands; ++i) { m = mid[i].run(midC[i], m); sd = side[i].run(sideC[i], sd); }
            const float wl = m + sd, wr = m - sd;
            const float tMk = std::pow(10.0f, mkDb / 20.0f);
            mixS += (tMix - mixS) * fast; outS += (tOut - outS) * fast; delS += (tDel - delS) * fast; mkS += (tMk - mkS) * fast;
            const float pl = dl + (wl * mkS - dl) * mixS, pr = dr + (wr * mkS - dr) * mixS;
            // delta listen: what was removed from the instrumental (all bands, or only the soloed band)
            const float xl = sb >= 0 ? ms + ss : wl, xr = sb >= 0 ? ms - ss : wr;
            const float ql = dl + (xl - dl) * mixS, qr = dr + (xr - dr) * mixS;
            const float yl = pl + ((dl - ql) - pl) * delS, yr = pr + ((dr - qr) - pr) * delS;
            l[k] = yl * outS; r[k] = yr * outS;
            outTap.push(0.5f * (l[k] + r[k]));
        }
        for (int i = 0; i < kBands; ++i) { meterCut[i].store(gain[i], std::memory_order_relaxed); meterHit[i].store(hit[i], std::memory_order_relaxed); }
        meterVoc.store(powerDb(vTotEnv), std::memory_order_relaxed); meterMakeup.store(mkDb, std::memory_order_relaxed);
        float p = 0; for (int i = 0; i < kBands; ++i) p += iEnv[i];
        meterInst.store(powerDb(p), std::memory_order_relaxed);
    }
};

} // namespace ok
