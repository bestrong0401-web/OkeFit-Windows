#include "../Source/OkeDsp.h"
#include <cstdio>
#include <memory>
#include <random>
using namespace ok;
static int failures = 0;
#define CHECK(c, m) do { const bool pass_ = (c); printf("%s %s\n", pass_ ? "PASS" : "FAIL", m); if (!pass_) ++failures; } while (0)
static const double FS = 48000.0;

static std::vector<float> noise(int n, unsigned seed, float amp) { std::mt19937 g(seed); std::normal_distribution<float> d(0, amp); std::vector<float> v((size_t)n); for (auto& x : v) x = d(g); return v; }
static std::vector<float> bandNoise(int n, unsigned seed, float amp, double f, double q) {
    auto v = noise(n, seed, 1.0f); auto c = design(Shape::BandPass, FS, f, q, 0); State s, s2, s3; double e = 0;
    for (auto& x : v) { x = s3.run(c, s2.run(c, s.run(c, x))); e += double(x) * x; } const float g = amp / float(std::sqrt(e / n)); for (auto& x : v) x *= g; return v;
}
static double bandRms(const std::vector<float>& v, size_t from, double f) { // level through a band-pass at f (dB)
    auto c = design(Shape::BandPass, FS, f, 2.0, 0); State s; double e = 0; size_t cnt = 0;
    for (size_t i = 0; i < v.size(); ++i) { const float y = s.run(c, v[i]); if (i >= from) { e += double(y) * y; ++cnt; } }
    return 10 * std::log10(e / double(cnt) + 1e-20);
}
struct Run { std::vector<float> l, r; };
static Run run(const Settings& s, const std::vector<float>& iL, const std::vector<float>& iR, const std::vector<float>* voc) {
    auto e = std::make_unique<Engine>(); e->prepare(FS); Run o { iL, iR }; const int n = int(iL.size());
    for (int i = 0; i < n; i += 480) { const int m = std::min(480, n - i); e->process(&o.l[size_t(i)], &o.r[size_t(i)], m, s, voc ? &(*voc)[size_t(i)] : nullptr, voc ? &(*voc)[size_t(i)] : nullptr); }
    return o;
}
int main() {
    const int N = int(FS * 6);
    // inst: broadband noise; vocal: band noise around 2 kHz
    auto inst = noise(N, 1, 0.1f); auto vocal = bandNoise(N, 2, 0.1f, 2300, 0.8);
    Settings s; s.pocket = 10; s.depth = 8; s.center = 0; for (auto& c : s.cap) c = 10; s.comp = false;
    {   // no sidechain: transparent, zero latency
        Settings d; auto o = run(d, inst, inst, nullptr); double err = 0; for (int i = 0; i < N; ++i) err = std::max(err, double(std::abs(o.l[size_t(i)] - inst[size_t(i)])));
        CHECK(err < 1e-4, "no sidechain = transparent and zero latency"); }
    {   // collision at 2.3 kHz is carved, far-away bands are not
        auto o = run(s, inst, inst, &vocal); const size_t f = size_t(FS * 3);
        const double c = bandRms(o.l, f, 2300) - bandRms(inst, f, 2300), lo = bandRms(o.l, f, 140) - bandRms(inst, f, 140), hi = bandRms(o.l, f, 12500) - bandRms(inst, f, 12500);
        printf("  cut@2.3k %.2f dB, @140 %.2f, @12.5k %.2f\n", c, lo, hi);
        CHECK(c < -3.0, "carves the inst where the vocal is");
        CHECK(std::abs(lo) < 1.5 && std::abs(hi) < 1.5, "leaves distant bands alone");
        CHECK(c > -11.0, "never cuts far deeper than DEPTH (+overlap margin)");
        CHECK(c < -5.5, "honest: reaches most of DEPTH at full POCKET"); }
    {   // very quiet inst under a loud vocal: nothing to mask
        std::vector<float> quiet(inst); for (auto& x : quiet) x *= 0.003f; auto o = run(s, quiet, quiet, &vocal); const size_t f = size_t(FS * 3);
        const double c = bandRms(o.l, f, 2300) - bandRms(quiet, f, 2300); printf("  quiet inst cut %.2f dB\n", c);
        CHECK(c > -1.0, "quiet inst is left alone"); }
    {   // band cap 0 disables that band (its own bell stays flat, the others still cut)
        auto narrow = bandNoise(N, 2, 0.1f, 2300, 2.5); Settings z = s; z.cap[8] = 0;
        auto e = std::make_unique<Engine>(); e->prepare(FS); auto l = inst, r = inst;
        for (int i = 0; i < N; i += 480) e->process(&l[size_t(i)], &r[size_t(i)], 480, z, &narrow[size_t(i)], &narrow[size_t(i)]);
        const float g8 = e->meterCut[8].load(); float other = 0; for (int i = 0; i < kBands; ++i) if (i != 8) other = std::min(other, e->meterCut[i].load());
        printf("  cap8=0: band8 %.2f dB, others min %.2f dB\n", g8, other);
        CHECK(g8 > -0.05f && other < -1.5f, "band cap 0 keeps that band flat"); }
    {   // POCKET 0 = no cut
        Settings z = s; z.pocket = 0; auto o = run(z, inst, inst, &vocal); const size_t f = size_t(FS * 3);
        CHECK(std::abs(bandRms(o.l, f, 2300) - bandRms(inst, f, 2300)) < 0.3, "pocket 0 = no cut"); }
    {   // CENTER 10: side-only material is untouched, mid is carved
        Settings z = s; z.center = 10; std::vector<float> nl = inst, nr(inst); for (auto& x : nr) x = -x; // pure side
        auto o = run(z, nl, nr, &vocal); const size_t f = size_t(FS * 3);
        CHECK(std::abs(bandRms(o.l, f, 2300) - bandRms(nl, f, 2300)) < 0.5, "center=10 leaves side content untouched");
        auto om = run(z, inst, inst, &vocal); CHECK(bandRms(om.l, f, 2300) - bandRms(inst, f, 2300) < -3.0, "center=10 still carves mid content"); }
    {   // release: gain recovers after the vocal stops
        auto v2 = vocal; for (size_t i = size_t(FS * 2); i < v2.size(); ++i) v2[i] = 0; auto o = run(s, inst, inst, &v2);
        std::vector<float> tail(o.l.begin() + int(FS * 4.5), o.l.end()), ref(inst.begin() + int(FS * 4.5), inst.end());
        CHECK(std::abs(bandRms(tail, 0, 2300) - bandRms(ref, 0, 2300)) < 0.5, "recovers after the vocal stops"); }
    {   // delta = removed part, mix 10: dry - wet
        Settings d = s; d.delta = true; auto od = run(d, inst, inst, &vocal), ow = run(s, inst, inst, &vocal); double err = 0;
        for (int i = int(FS * 3); i < N; ++i) err = std::max(err, double(std::abs(od.l[size_t(i)] - (inst[size_t(i)] - ow.l[size_t(i)]))));
        CHECK(err < 1e-3, "delta listen = what was removed"); }
    {   // hold: a 400 ms gap in the vocal keeps most of the cut (natural), while NATURAL 0 lets go
        auto v2 = vocal; for (size_t i = size_t(FS * 3.0); i < size_t(FS * 3.4); ++i) v2[i] = 0;
        Settings a = s; a.natural = 6; Settings b = s; b.natural = 0;
        auto oa = run(a, inst, inst, &v2), ob = run(b, inst, inst, &v2), ref = run(a, inst, inst, &vocal);
        auto seg = [&](const std::vector<float>& v) { return std::vector<float>(v.begin() + int(FS * 3.3), v.begin() + int(FS * 3.4)); };
        auto sref = seg(inst); const double ca = bandRms(seg(oa.l), 0, 2300) - bandRms(sref, 0, 2300), cb = bandRms(seg(ob.l), 0, 2300) - bandRms(sref, 0, 2300);
        const double cf = bandRms(std::vector<float>(ref.l.begin() + int(FS * 3.3), ref.l.begin() + int(FS * 3.4)), 0, 2300) - bandRms(sref, 0, 2300);
        printf("  gap cut: natural6 %.2f, natural0 %.2f, continuous %.2f\n", ca, cb, cf);
        CHECK(ca < cf * 0.5 && ca < cb - 0.5, "NATURAL holds the cut through short gaps"); }
    {   // loudness compensation raises the level when something is cut
        Settings a = s; a.comp = true; auto oa = run(a, inst, inst, &vocal), ob = run(s, inst, inst, &vocal); double ea = 0, eb = 0;
        for (int i = int(FS * 3); i < N; ++i) { ea += double(oa.l[size_t(i)]) * oa.l[size_t(i)]; eb += double(ob.l[size_t(i)]) * ob.l[size_t(i)]; }
        const double d = 10 * std::log10(ea / eb); printf("  compensation +%.2f dB\n", d); CHECK(d > 0.2 && d < 3.0, "compensation adds a little level while cutting"); }
    {   // per-band delta solo: only the 2.3 kHz band shows up
        Settings d = s; d.delta = true; d.deltaBand = 8; auto o = run(d, inst, inst, &vocal); const size_t f = size_t(FS * 3);
        const double hi = bandRms(o.l, f, 2300), lo = bandRms(o.l, f, 140); printf("  band delta 2.3k %.1f dB vs 140 Hz %.1f dB\n", hi, lo);
        auto all = s; all.delta = true; auto oall = run(all, inst, inst, &vocal);
        CHECK(hi > lo + 12.0 && bandRms(o.l, f, 2300) <= bandRms(oall.l, f, 2300) + 0.5, "band delta isolates one band"); }
    {   // power off
        Settings p = s; p.power = false; auto o = run(p, inst, inst, &vocal); const size_t f = size_t(FS * 3);
        CHECK(std::abs(bandRms(o.l, f, 2300) - bandRms(inst, f, 2300)) < 0.3, "power off = transparent"); }
    {   // silence stays silent and finite
        std::vector<float> z(N, 0.0f); auto o = run(s, z, z, &z); bool ok = true; for (float x : o.l) if (!std::isfinite(x) || x != 0.0f) ok = false; CHECK(ok, "silence in = silence out"); }
    {   // hostile input stays finite
        auto big = noise(N, 9, 4.0f); auto o = run(s, big, big, &big); bool ok = true; for (float x : o.l) if (!std::isfinite(x)) ok = false; CHECK(ok, "loud input stays finite"); }
    {   // analyzer resolves a 30 Hz sine
        Tap t; for (int i = 0; i < 16384; ++i) t.push(float(std::sin(2 * kPi * 30 * i / 48000.0))); auto sp = t.spectrum(48000, 256);
        int p = int(std::max_element(sp.begin(), sp.end()) - sp.begin()); const double f = 20 * std::pow(1000.0, (p + 0.5) / 256); CHECK(f > 24 && f < 38, "analyzer resolves 30 Hz"); }
    printf("%d failure(s)\n", failures);
    return failures ? 1 : 0;
}
