// Chainsawz DSP tests: measurements with limits. Run by tools/run_tests.py. SPDX-License-Identifier: MIT
#include "saw_engine.h"
#include "saw_map.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <string>
#include <vector>

using namespace cs;

static int gFail = 0;
#define CHECK(cond, ...) do { if (!(cond)) { ++gFail; std::printf("  FAIL "); std::printf(__VA_ARGS__); std::printf("\n"); } } while (0)

static const double SR = 44100.0, PI = 3.14159265358979323846;
typedef std::vector<float> Buf;

struct Out { Buf l, r; };

static std::unique_ptr<Engine> make() { std::unique_ptr<Engine> e(new Engine()); e->prepare((float)SR); return e; }

static Out render(const float* v, const Buf& inL, const Buf* inR = nullptr, int block = 128)
{
    auto e = make();
    e->set(toSettings(v));
    Out o; o.l.resize(inL.size()); o.r.resize(inL.size());
    const Buf& R = inR ? *inR : inL;
    for (size_t p = 0; p < inL.size(); p += block)
    {
        const int n = (int)std::min((size_t)block, inL.size() - p);
        e->process(&inL[p], &R[p], &o.l[p], &o.r[p], n);
    }
    return o;
}

static void defs(float* v) { for (int i = 0; i < kNumParams; ++i) v[i] = kDef[i]; }

static Buf sine(double f, double amp, double sec)
{
    Buf b((size_t)(sec * SR));
    for (size_t i = 0; i < b.size(); ++i) b[i] = (float)(amp * std::sin(2 * PI * f * i / SR));
    return b;
}

// amplitude of one frequency (Blackman-Harris window)
static double tone(const Buf& x, double f, size_t from, size_t len)
{
    double re = 0, im = 0, ws = 0;
    for (size_t i = 0; i < len; ++i)
    {
        const double t = 2 * PI * i / (len - 1);
        const double w = 0.35875 - 0.48829 * std::cos(t) + 0.14128 * std::cos(2 * t) - 0.01168 * std::cos(3 * t);
        re += w * x[from + i] * std::cos(2 * PI * f * i / SR);
        im += w * x[from + i] * std::sin(2 * PI * f * i / SR);
        ws += w;
    }
    return 2.0 * std::sqrt(re * re + im * im) / ws;
}
static double dB(double a) { return 20 * std::log10(a + 1e-12); }
static double rms(const Buf& x, size_t a, size_t b) { double s = 0; for (size_t i = a; i < b; ++i) s += (double)x[i] * x[i]; return std::sqrt(s / (b - a)); }
static double peak(const Buf& x) { double p = 0; for (float v : x) p = std::max(p, (double)std::fabs(v)); return p; }

// ---- level: the same two signals and K-weighting as the family's level_check -------------------------------
static Buf pluckSig()
{
    Buf b((size_t)(8 * SR));
    const double notes[4] = { 110.0, 146.83, 164.81, 98.0 };
    for (size_t i = 0; i < b.size(); ++i)
    {
        const double t = i / SR, tn = std::fmod(t, 0.5), f = notes[(int)(t / 0.5) % 4];
        b[i] = (float)(0.5 * std::exp(-tn / 0.12) * (2.0 * std::fmod(tn * f, 1.0) - 1.0));
    }
    return b;
}
static Buf padSig()
{
    Buf b((size_t)(8 * SR));
    const double n[3] = { 220.0, 277.18, 329.63 };
    for (size_t i = 0; i < b.size(); ++i)
    {
        double s = 0;
        for (double f : n) s += 2.0 * std::fmod(i * f / SR, 1.0) - 1.0;
        b[i] = (float)(0.18 * s);
    }
    return b;
}
struct Biquad { double b0, b1, b2, a1, a2, z1 = 0, z2 = 0;
    double run(double x) { double y = b0 * x + z1; z1 = b1 * x - a1 * y + z2; z2 = b2 * x - a2 * y; return y; } };
static double loud(const Buf& x)
{
    Biquad s1, s2;
    { double f0 = 1681.974450955533, G = 3.999843853973347, Q = 0.7071752369554196, K = std::tan(PI * f0 / SR),
             Vh = std::pow(10.0, G / 20.0), Vb = std::pow(Vh, 0.4996667741545416), a0 = 1 + K / Q + K * K;
      s1 = { (Vh + Vb * K / Q + K * K) / a0, 2 * (K * K - Vh) / a0, (Vh - Vb * K / Q + K * K) / a0, 2 * (K * K - 1) / a0, (1 - K / Q + K * K) / a0 }; }
    { double f0 = 38.13547087602444, Q = 0.5003270373238773, K = std::tan(PI * f0 / SR), a0 = 1 + K / Q + K * K;
      s2 = { 1, -2, 1, 2 * (K * K - 1) / a0, (1 - K / Q + K * K) / a0 }; }
    double s = 0; size_t n = 0;
    for (size_t i = 0; i < x.size(); ++i) { const double y = s2.run(s1.run(x[i])); if (i >= (size_t)SR) { s += y * y; ++n; } }
    return 10 * std::log10(s / n + 1e-20);
}
static double gPl = 0, gPd = 0;
static double relLevel(const float* v, const Buf& pl, const Buf& pd, double* pk = nullptr)
{
    const Out a = render(v, pl), b = render(v, pd);
    if (pk) *pk = std::max(peak(a.l), peak(b.l));
    gPl = loud(a.l) - loud(pl); gPd = loud(b.l) - loud(pd);
    return 0.5 * (gPl + gPd);
}


// ---- one gyrator band, measured on the filter itself -------------------------------------------------------
static double bandDb(int which, float gain, double f)
{
    SvfK lo, mid, pre; lo.set(kLowHz, kLowQ, (float)SR); mid.set(kMidHz, kMidQ, (float)SR); pre.set(kPreHz, kPreQ, (float)SR);
    Svf a, b;
    Buf x = sine(f, 1.0, 0.6), y(x.size());
    for (size_t i = 0; i < x.size(); ++i) y[i] = which == 0 ? Gyrator::one(lo, a, x[i], gain) : Gyrator::pair(mid, a, pre, b, x[i], gain);
    return dB(tone(y, f, x.size() / 2, x.size() / 2));
}
static double thd(const Buf& x, double f)
{
    const size_t a = (size_t)SR / 2, n = (size_t)SR / 2;
    const double f0 = tone(x, f, a, n);
    double h = 0; for (int k = 2; k <= 12; ++k) { const double v = tone(x, f * k, a, n); h += v * v; }
    return 100 * std::sqrt(h) / f0;
}
static unsigned gR = 1;
static float white() { gR = gR * 1103515245u + 12345u; return (gR >> 16) / 32768.f - 1.f; }

int main()
{
    const Buf pl = pluckSig(), pd = padSig();
    float v[kNumParams];

    std::printf("== gyrators\n");
    for (int which = 0; which < 2; ++which)
    {
        double pk = -99, pf = 0, cut = 99, cf = 0;
        for (double f = which ? 500 : 45; f < (which ? 2400 : 180); f *= 1.01)
        {
            const double u = bandDb(which, 10.f, f), d = bandDb(which, 0.1f, f);
            if (u > pk) { pk = u; pf = f; }
            if (d < cut) { cut = d; cf = f; }
        }
        std::printf("  %s: boost %+.1f dB at %.0f Hz, cut %+.1f dB at %.0f Hz; flat setting %+.2f dB\n",
                    which ? "High pair" : "Low", pk, pf, cut, cf, bandDb(which, 1.f, which ? 1100 : 87));
        CHECK(std::fabs(pk + cut) < 1.0, "cut is not the mirror of boost");
        CHECK(pk > 18.0 && pk < 24.0, "boost %.1f", pk);
        if (!which) CHECK(std::fabs(pf - 87) < 3 && std::fabs(cf - 87) < 3, "Low centre %.0f", pf);
        else CHECK(pf > 900 && pf < 1350, "High centre %.0f", pf);
    }

    std::printf("== crossover: the diode table eats small signals\n");
    {
        static DiodeTables t; t.build();
        Curve c;
        for (float r : { 0.f, 0.4f, 1.f })
        {
            c.set(t, 0, r);
            std::printf("  Rip %3.0f: out at 0.05 V %.4f, 0.2 V %.3f, 0.6 V %.3f, 3 V %.3f\n", r * 100.0, c.at(0.05f), c.at(0.2f), c.at(0.6f), c.at(3.f));
        }
        c.set(t, 0, 0.f); const float a = c.at(0.05f); c.set(t, 0, 0.4f); const float b = c.at(0.05f);
        CHECK(a > 0.045f && b < 0.3f * a, "no crossover: %f %f", a, b);
    }

    std::printf("== the three tone bands with LOW and HIGH at maximum (the EQ alone), re 400 Hz\n");
    {
        auto eq = [&](double f) { return bandDb(0, 10.f, f) + bandDb(1, 10.f, f); };
        const double r = eq(400);
        std::printf("  87 Hz %+.1f, 200 %+.1f, 958 %+.1f, 1100 %+.1f, 1278 %+.1f, 5k %+.1f dB\n", eq(87) - r, eq(200) - r, eq(958) - r, eq(1100) - r, eq(1278) - r, eq(5000) - r);
        CHECK(eq(87) - r > 10 && eq(1100) - r > 9, "no suspension bridge");
    }

    std::printf("== whole circuit, everything at maximum: white noise at -40 dBFS, band levels re 400 Hz\n");
    {
        defs(v); v[kDimed] = 1; v[kGate] = 0;
        Buf n((size_t)(3 * SR)); gR = 5; for (float& s : n) s = 0.01f * white();
        const Out o = render(v, n);
        auto band = [&](double f) { double s = 0; int c = 0; for (double g = f * 0.94; g < f * 1.06; g += f * 0.004) { const double a = tone(o.l, g, (size_t)SR, 32768); s += a * a; ++c; } return 10 * std::log10(s / c); };
        const double ref = band(400);
        const double lo = band(87) - ref, mid = band(1100) - ref, top = band(9000) - ref;
        std::printf("  87 Hz %+.1f, 958 %+.1f, 1100 %+.1f, 1278 %+.1f, 4k %+.1f, 9k %+.1f dB\n", lo, band(958) - ref, mid, band(1278) - ref, band(4000) - ref, top);
        CHECK(lo > 6 && mid > 6, "no suspension bridge: %.1f %.1f", lo, mid);
    }

    std::printf("== drive: THD of 220 Hz, level of a -30 dBFS tone (Dist 0 / 50 / 100, EQ flat)\n");
    for (float d : { 0.f, 50.f, 100.f })
    {
        defs(v); v[kDist] = d; v[kLow] = 50; v[kHigh] = 50;
        const Out o = render(v, sine(220, 0.1, 1.0));
        const Out q = render(v, sine(220, 0.0316, 1.0));
        const double t = thd(o.l, 220);
        std::printf("  Dist %3.0f: THD %3.0f %% at -20 dBFS, -30 dBFS tone comes out at %.1f dB\n", d, t, dB(tone(q.l, 220, (size_t)SR / 2, (size_t)SR / 2)));
        CHECK(t > 10, "no distortion at Dist %.0f", d);
    }

    std::printf("== aliasing, 5 kHz at -6 dBFS, Dist 100, Air open, EQ flat / dimed\n");
    for (int e = 0; e < 3; ++e)
    {
        defs(v); v[kDist] = 100; v[kAir] = 100; v[kGate] = 0; v[kLow] = 50; v[kHigh] = 50;
        if (e == 1) v[kDimed] = 1;
        if (e == 2) { v[kMode] = 1; v[kRip] = 100; }
        const Out o = render(v, sine(5000, 0.5, 1.5));
        const size_t a = (size_t)SR / 2, n = (size_t)SR;
        const double f0 = tone(o.l, 5000, a, n);
        double worst = 0, wf = 0;
        for (double f = 60; f < 20000; f += 7.0)
        {
            if (std::fabs(f - std::round(f / 5000.0) * 5000.0) < 40.0) continue;
            const double m = tone(o.l, f, a, 8192 * 2);
            if (m > worst) { worst = m; wf = f; }
        }
        std::printf("  case %d: worst alias %6.1f dB below the 5 kHz (at %.0f Hz)\n", e, dB(f0) - dB(worst), wf);
        CHECK(dB(f0) - dB(worst) > 45, "aliases, case %d", e);
    }

    std::printf("== gate: -20 dBFS burst 0.5 s then silence; chatter on a slow fade\n");
    {
        auto e = make(); defs(v); e->set(toSettings(v));
        float o[2];
        double openMs = -1, closeMs = -1;
        const int on = (int)(0.5 * SR);
        for (int i = 0; i < (int)(1.2 * SR); ++i)
        {
            float x = i < on ? (float)(0.1 * std::sin(2 * PI * 196 * i / SR)) : 0.f;
            e->process(&x, &x, &o[0], &o[1], 1);
            if (openMs < 0 && e->gateOpen()) openMs = 1000.0 * i / SR;
            if (i > on && closeMs < 0 && !e->gateOpen()) closeMs = 1000.0 * (i - on) / SR;
        }
        std::printf("  opens after %.2f ms, closes %.0f ms after the note stops\n", openMs, closeMs);
        CHECK(openMs >= 0 && openMs < 3, "slow gate");
        CHECK(closeMs > 20 && closeMs < 160, "gate close %.0f ms", closeMs);
        for (double f : { 45.0, 196.0 })
        {
            auto g = make(); defs(v); g->set(toSettings(v));
            int flips = 0; bool was = false;
            for (int i = 0; i < (int)(4 * SR); ++i)
            {
                const double t = i / SR;
                float x = (float)(0.02 * std::exp(-t / 1.0) * std::sin(2 * PI * f * t) + 0.0001 * white());
                g->process(&x, &x, &o[0], &o[1], 1);
                if (g->gateOpen() != was) { was = g->gateOpen(); ++flips; }
            }
            std::printf("  %.0f Hz fading noisy note: gate changed state %d times\n", f, flips);
            CHECK(flips <= 2, "chatter at %.0f Hz: %d", f, flips);
        }
    }

    std::printf("== bypass, silence, idle noise, DC\n");
    {
        defs(v); v[kEngage] = 0;
        Buf n((size_t)SR); for (size_t i = 0; i < n.size(); ++i) n[i] = (float)(0.7 * std::sin(i * 0.37) * std::sin(i * 0.011));
        const Out o = render(v, n);
        CHECK(std::memcmp(o.l.data(), n.data(), n.size() * sizeof(float)) == 0, "bypass is not bit exact");
        defs(v); v[kDimed] = 1;
        Buf z((size_t)SR, 0.f);
        const double pz = peak(render(v, z).l);
        CHECK(pz < 1e-5, "silence comes out at %g", pz);
        Buf q((size_t)(2 * SR)); gR = 9; for (float& s : q) s = 5.5e-5f * white();          // -90 dBFS rms
        Buf r((size_t)(2 * SR)); for (float& s : r) s = 5.5e-4f * white();                  // -70 dBFS rms
        const double a = dB(rms(render(v, q).l, (size_t)SR, q.size())), b = dB(rms(render(v, r).l, (size_t)SR, r.size()));
        v[kGate] = 0; const double c = dB(rms(render(v, q).l, (size_t)SR, q.size()));
        std::printf("  Dimed idle: -90 dBFS noise -> %.1f dBFS (gate 30), %.1f (gate off); -70 dBFS noise -> %.1f (gate 30)\n", a, c, b);
        CHECK(a < -100 && b < -90 && c < -70, "idle noise audible");
        defs(v);
        const Out od = render(v, pd);
        double dc = 0; for (size_t i = (size_t)SR; i < od.l.size(); ++i) dc += od.l[i];
        dc /= (double)(od.l.size() - (size_t)SR);
        std::printf("  DC %.5f\n", dc);
        CHECK(std::fabs(dc) < 0.002, "DC %f", dc);
    }

    std::printf("== Sub Blend keeps an 808 (45 Hz at -12 dBFS)\n");
    {
        defs(v);
        Buf s = sine(45, 0.25, 1.5);
        auto f45 = [&] { return dB(tone(render(v, s).l, 45, (size_t)SR / 2, (size_t)SR) / 0.25); };
        const double a0 = f45(); v[kSub] = 50; const double a50 = f45(); v[kSub] = 100; const double a100 = f45();
        v[kDimed] = 1; const double d100 = f45();
        std::printf("  45 Hz fundamental re input: sub 0 %.1f dB, 50 %.1f, 100 %.1f, 100 dimed %.1f dB\n", a0, a50, a100, d100);
        CHECK(a100 > -1.5 && a100 < 1.5, "sub lost or doubled: %.1f", a100);
        CHECK(a50 > -8.0, "clean and fuzz cancel at half: %.1f", a50);
    }

    std::printf("== Tight, Air, High Freq, Mode, Rip\n");
    {
        defs(v); v[kDist] = 20; v[kLow] = 50; v[kHigh] = 50; v[kGate] = 0; v[kRip] = 0;
        auto at = [&](double f) { return dB(tone(render(v, sine(f, 0.01, 0.8)).l, f, (size_t)(0.3 * SR), (size_t)(0.5 * SR))); };
        const double t0 = at(80); v[kTight] = 100; const double t1 = at(80); v[kTight] = 15;
        std::printf("  Tight: 80 Hz %.1f -> %.1f dB\n", t0, t1); CHECK(t1 < t0 - 6, "Tight");
        Buf n((size_t)(2 * SR)); gR = 3; for (float& s : n) s = 0.05f * white();
        auto hf = [&](double f) { const Out o = render(v, n); double s = 0; for (double g = f; g < f + 200; g += 9) { const double a = tone(o.l, g, (size_t)SR / 2, (size_t)SR); s += a * a; } return 10 * std::log10(s); };
        v[kAir] = 100; const double h1 = hf(10000); v[kAir] = 0; const double h0 = hf(10000); v[kAir] = 60;
        std::printf("  Air: 10 kHz %.1f -> %.1f dB\n", h1, h0); CHECK(h1 > h0 + 12, "Air");
        v[kHigh] = 100; const double a6 = at(600), a2 = at(1700);
        v[kHighFreq] = 0; const double b6 = at(600); v[kHighFreq] = 100; const double b2 = at(1700); v[kHighFreq] = 50;
        std::printf("  High Freq: 600 Hz %+.1f dB when moved down, 1.7 kHz %+.1f dB when moved up\n", b6 - a6, b2 - a2);
        CHECK(b6 > a6 + 4 && b2 > a2 + 4, "High Freq");
    }

    std::printf("== clicks: Low, High, Dist, Rip, Sub, Engage, Clip moved while playing\n");
    {
        Buf s = sine(220, 0.25, 4.0), ol(s.size()), orr(s.size());
        defs(v); v[kBend] = 1;
        auto e = make();
        e->set(toSettings(v));
        for (size_t p = 0; p < s.size(); p += 128)
        {
            const int n = (int)std::min((size_t)128, s.size() - p);
            const int step = (int)(p / 8192);
            v[kLow] = (float)((step * 37) % 101); v[kHigh] = (float)((step * 61) % 101); v[kDist] = (float)((step * 53) % 101);
            v[kRip] = (float)((step * 29) % 101); v[kSub] = (float)((step % 3) * 50); v[kBClip] = (float)((step / 3) % 3);
            v[kEngage] = (step % 7) == 6 ? 0.f : 1.f; v[kDimed] = (step % 5) == 4;
            e->set(toSettings(v));
            e->process(&s[p], &s[p], &ol[p], &orr[p], n);
        }
        double jump = 0; for (size_t i = 100; i < ol.size(); ++i) jump = std::max(jump, (double)std::fabs(ol[i] - ol[i - 1]));
        // the reference: the largest step of the same moves' settings held still (each already 0.5 s settled)
        double ref = 0;
        for (int step = 0; step < 22; ++step)
        {
            defs(v); v[kBend] = 1; v[kLow] = (float)((step * 37) % 101); v[kHigh] = (float)((step * 61) % 101); v[kDist] = (float)((step * 53) % 101);
            v[kRip] = (float)((step * 29) % 101); v[kSub] = (float)((step % 3) * 50); v[kBClip] = (float)((step / 3) % 3); v[kDimed] = (step % 5) == 4;
            const Buf o2 = render(v, Buf(s.begin(), s.begin() + (size_t)SR)).l;
            for (size_t i = (size_t)SR / 2; i < o2.size(); ++i) ref = std::max(ref, (double)std::fabs(o2[i] - o2[i - 1]));
        }
        std::printf("  largest step %.3f, the same settings held still %.3f\n", jump, ref);
        CHECK(jump < std::max(1.6 * ref, 0.15), "a click: %.3f", jump);
    }

    std::printf("== Bend off is bit identical\n");
    {
        defs(v);
        const Out a = render(v, pd);
        for (int i = kBHowl; i <= kBCold; ++i) v[i] = 100;
        v[kBClip] = 2;
        const Out b = render(v, pd);
        CHECK(std::memcmp(a.l.data(), b.l.data(), a.l.size() * 4) == 0, "bends leak with Bend off");
        for (int i = kBHowl; i <= kBClip; ++i)
        {
            defs(v); v[kBend] = 1; v[i] = i == kBClip ? 1.f : 100.f;
            const Out c = render(v, pd);
            double d = 0; for (size_t q = 0; q < c.l.size(); ++q) d = std::max(d, (double)std::fabs(c.l[q] - a.l[q]));
            std::printf("  bend %d: largest difference %.3f, peak %.2f\n", i - kBHowl, d, peak(c.l));
            CHECK(d > 0.005, "bend %d does nothing", i);
            CHECK(peak(c.l) < 0.9 && std::isfinite(rms(c.l, 0, c.l.size())), "bend %d unbounded", i);
        }
    }

    std::printf("== levels and programs (K-weighted re bypass)\n");
    {
        for (const ProgDef& p : programs())
        {
            programValues(p, v);
            double pk;
            const double l = relLevel(v, pl, pd, &pk);
            std::printf("  %-20s mean %+5.2f  pluck %+5.2f  pad %+5.2f dB  peak %.2f\n", p.name, l, gPl, gPd, pk);
            CHECK(l > -4.5 && l < 3.5 && pk < 0.9, "%s level %.2f peak %.2f", p.name, l, pk);
        }
        defs(v); const double l0 = relLevel(v, pl, pd);
        CHECK(l0 > -1.5 && l0 < 2.0, "default level %.2f", l0);
    }

    std::printf("== stress: random settings, random block sizes, stereo, NaN\n");
    {
        auto e = make();
        unsigned r = 7;
        auto rnd = [&] { r ^= r << 13; r ^= r >> 17; r ^= r << 5; return (r >> 8) / 16777216.f; };
        float a[512], b[512], ol[512], orr[512];
        double worst = 0; size_t total = 0, k = 0;
        defs(v);
        while (total < (size_t)(30 * SR))
        {
            if (rnd() < 0.3f)
            {
                defs(v);
                v[kTrim] = -24 + 36 * rnd();
                for (int i : { kLevel, kLow, kHigh, kDist, kRip, kTight, kGate, kSub, kHighFreq, kAir, kBHowl, kBRectify, kBSag, kBGyro, kBStroke, kBCold }) v[i] = 100 * rnd();
                v[kSubFreq] = 50 + 250 * rnd(); v[kMode] = rnd() < 0.5f; v[kDimed] = rnd() < 0.2f; v[kBClip] = (float)(int)(rnd() * 2.99f);
                v[kEngage] = rnd() < 0.85f; v[kBend] = rnd() < 0.5f;
                e->set(toSettings(v));
            }
            const int n = 1 + (int)(rnd() * 511);
            const float amp = rnd() < 0.05f ? 8.f : rnd();
            for (int i = 0; i < n; ++i, ++k) { a[i] = amp * (rnd() * 2 - 1); b[i] = amp * (float)std::sin(k * 0.02); }
            if (rnd() < 0.01f) a[0] = std::nanf("");
            e->process(a, b, ol, orr, n);
            for (int i = 0; i < n; ++i)
            {
                if (v[kEngage] < 0.5f) continue;
                if (!std::isfinite(ol[i]) || !std::isfinite(orr[i])) { worst = 1e9; }
                else worst = std::max(worst, (double)std::max(std::fabs(ol[i]), std::fabs(orr[i])));
            }
            total += n;
        }
        std::printf("  30 s, largest output while engaged %.2f\n", worst);
        CHECK(worst < 8.5, "stress output %g", worst);
    }

    std::printf("== load and CPU (stereo, this PC)\n");
    {
        const auto t0 = std::chrono::steady_clock::now();
        auto first = make();
        std::printf("  tables built in %.0f ms\n", 1000.0 * std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count());
        double worst = 0; const char* wn = "";
        for (const ProgDef& p : programs())
        {
            programValues(p, v);
            double best = 1e9;
            first->reset();
            first->set(toSettings(v));
            Buf ol(pd.size()), orr(pd.size());
            for (int t = 0; t < 40; ++t)          // the quickest of 40 slices of 0.1 s
            {
                const size_t at = (size_t)(t % 79) * 4410;
                const auto s0 = std::chrono::steady_clock::now();
                for (size_t q = at; q < at + 4410; q += 126)
                    first->process(&pd[q], &pl[q], &ol[q], &orr[q], (int)std::min((size_t)126, at + 4410 - q));
                best = std::min(best, std::chrono::duration<double>(std::chrono::steady_clock::now() - s0).count());
                if (ol[at] > 5.f) std::printf("!");
            }
            const double pc = 100.0 * best / 0.1;
            if (pc > worst) { worst = pc; wn = p.name; }
        }
        std::printf("  worst program %s: %.2f %% of one core\n", wn, worst);
        CHECK(worst < 3.0, "CPU %.2f %%", worst);
    }

    std::printf(gFail ? "\n%d CHECK(S) FAILED\n" : "\nALL CHECKS PASSED\n", gFail);
    return gFail ? 1 : 0;
}
