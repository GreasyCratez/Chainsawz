// saw_engine.h - Chainsawz: a stage-by-stage model of the Swedish-buzz distortion circuit.
//
// SPDX-License-Identifier: MIT
//
// Signal flow, per channel (volts in the modelled circuit, 1.0 full scale = kVin volts):
//
//   in -> gate key
//      -> [4x up] -> input high-pass + TIGHT -> transistor 1 (DIST sets its drive) -> transistor 2
//      -> op-amp stage (clean + asymmetric soft clipping) -> germanium pair IN SERIES (crossover, RIP)
//      -> diodes to ground (hard clipping)            [these two are one table, anti-aliased (ADAA)]
//      -> [4x down] -> AIR low-pass -> DC blocker -> LOW gyrator -> the two HIGH gyrators (in parallel)
//      -> gate -> LEVEL -> clean SUB BLEND (fuzz high-passed, clean low-passed) -> Out Trim -> safety knee
//
// Values: docs/DESIGN.md says which are published and which are our reading.
// Nothing here allocates; the tables are fixed arrays filled by buildTables().

#pragma once

#include "saw_resample.h"
#include "saw_params.h"

#include <algorithm>
#include <cmath>
#include <cstdint>

namespace cs {

constexpr float kVin = 0.25f;              // volts at the pedal's input for a full-scale sample
constexpr float kPiF = 3.14159265358979f;
constexpr int kChunk = 32;                 // control rate, samples
constexpr int kTab = 2049;                 // points of the diode table
constexpr float kVmax = 6.f;               // volts: the range of the diode table
constexpr int kRips = 9;                   // crossover strengths solved at load
constexpr float kLowHz = 87.f, kLowQ = 3.7f, kMidHz = 958.f, kMidQ = 3.4f, kPreHz = 1278.f, kPreQ = 3.7f;
constexpr float kEqDb = 20.f;              // LOW / HIGH: cut and boost

inline float clampf(float v, float lo, float hi) { return v < lo ? lo : (v > hi ? hi : v); }

// DIST etc: knob 0..100 -> the value shown and used
inline float tightHz(float v) { return 20.f * std::pow(30.f, v * 0.01f); }                    // 20 .. 600 Hz
inline float airHz(float v) { return 2500.f * std::pow(5.6f, v * 0.01f); }                    // 2.5 .. 14 kHz
inline float highRatio(float v) { return std::pow(2.f, (v - 50.f) * 0.014f); }                // +-0.7 octave
inline float eqDb(float v) { return (v - 50.f) * (kEqDb / 50.f); }
inline float ripScale(float v) { const float t = v * 0.025f; return t * std::sqrt(t); }       // 40 = one germanium pair

struct Settings
{
    float trim = 0.f;                        // dB
    float level = 50.f, low = 72.f, high = 72.f, dist = 78.f;
    bool engage = true, dimed = false, custom = false;
    float rip = 40.f, tight = 15.f, gate = 30.f, sub = 0.f, subFreq = 130.f, highFreq = 50.f, air = 60.f;
    bool bend = false;
    float howl = 0.f, rectify = 0.f, sag = 0.f, gyro = 0.f, stroke = 0.f, cold = 0.f;
    int clip = 0;
};

// ----- the two diode stages, solved once -------------------------------------------------------------------------
// series germanium pair into 10k: y + nVt asinh(y / 2 Is R) = v; then a resistor into diodes to ground: (v - y)/R = i(y)
struct DiodeTables
{
    float f[kNumClips][kRips][kTab];
    double F[kNumClips][kRips][kTab];        // antiderivative of the piecewise-linear f
    static double seriesGe(double v, double rip)
    {
        const double a = 0.040 * ripScale((float)(rip * 100.0)), b = 2.0 * 2.0e-7 * 10e3;
        if (a <= 0.0) return v;
        const double av = std::fabs(v);
        double lo = 0.0, hi = av;
        for (int i = 0; i < 48; ++i)
        {
            const double y = 0.5 * (lo + hi);
            (y + a * std::asinh(y / b) > av ? hi : lo) = y;
        }
        return v < 0 ? -lo : lo;
    }
    static double shunt(double v, int kind)
    {
        static const double is[kNumClips] = { 2.5e-9, 3.0e-18, 2.0e-7 }, nvt[kNumClips] = { 0.045, 0.050, 0.034 };
        const double R = 2.2e3, av = std::fabs(v);
        double lo = 0.0, hi = av;
        for (int i = 0; i < 48; ++i)
        {
            const double y = 0.5 * (lo + hi);
            (y + R * 2.0 * is[kind] * std::sinh(std::min(y / nvt[kind], 60.0)) > av ? hi : lo) = y;
        }
        return v < 0 ? -lo : lo;
    }
    static double stepV() { return 2.0 * kVmax / (kTab - 1); }
    void build()
    {
        const double h = stepV();
        for (int k = 0; k < kNumClips; ++k)
            for (int r = 0; r < kRips; ++r)
            {
                for (int i = 0; i < kTab; ++i) f[k][r][i] = (float)shunt(seriesGe(-kVmax + h * i, (double)r / (kRips - 1)), k);
                double s = 0.0;
                for (int i = 0; i < kTab; ++i)
                {
                    F[k][r][i] = s;
                    if (i + 1 < kTab) s += 0.5 * h * ((double)f[k][r][i] + (double)f[k][r][i + 1]);
                }
                const double mid = F[k][r][kTab / 2];
                for (int i = 0; i < kTab; ++i) F[k][r][i] -= mid;
            }
    }
};

struct Curve                                  // the table in use (blended between two crossover strengths)
{
    float f[kTab];
    double F[kTab];
    void set(const DiodeTables& t, int clip, float rip01)
    {
        const float p = clampf(rip01, 0.f, 1.f) * (kRips - 1);
        const int i = std::min(kRips - 2, (int)p);
        const float a = p - (float)i;
        for (int k = 0; k < kTab; ++k)
        {
            f[k] = t.f[clip][i][k] + a * (t.f[clip][i + 1][k] - t.f[clip][i][k]);
            F[k] = t.F[clip][i][k] + (double)a * (t.F[clip][i + 1][k] - t.F[clip][i][k]);
        }
    }
    void split(float v, int& i, float& t) const
    {
        const float p = (clampf(v, -kVmax, kVmax - 0.01f) + kVmax) * ((kTab - 1) / (2.f * kVmax));
        i = (int)p; t = p - (float)i;
    }
    float at(float v) const { int i; float t; split(v, i, t); return f[i] + t * (f[i + 1] - f[i]); }
    double integral(float v) const
    {
        int i; float t; split(v, i, t);
        const double h = 2.0 * kVmax / (kTab - 1);
        return F[i] + h * t * ((double)f[i] + 0.5 * t * ((double)f[i + 1] - (double)f[i]));
    }
};

// ----- small filters ---------------------------------------------------------------------------------------------
struct Lp1 { float z = 0.f; inline float run(float k, float x) { z += k * (x - z); return z; } };
inline float lpK(float f, float fs) { return 1.f - std::exp(-2.f * kPiF * std::min(f, 0.45f * fs) / fs); }

struct Svf                                    // trapezoidal state variable filter
{
    float ic1 = 0.f, ic2 = 0.f;
    void reset() { ic1 = ic2 = 0.f; }
};
struct SvfK
{
    float g = 0.f, k = 1.f, a1 = 1.f, a2 = 0.f, a3 = 0.f;
    void set(float f, float q, float fs)
    {
        g = std::tan(kPiF * std::min(f, 0.45f * fs) / fs); k = 1.f / q;
        a1 = 1.f / (1.f + g * (g + k)); a2 = g * a1; a3 = g * a2;
    }
    inline void tick(Svf& s, float x, float& bp, float& lp) const
    {
        const float v3 = x - s.ic2;
        bp = a1 * s.ic1 + a2 * v3;
        lp = s.ic2 + a2 * s.ic1 + a3 * v3;
        s.ic1 = 2.f * bp - s.ic1 + 1e-18f; s.ic2 = 2.f * lp - s.ic2;
    }
    inline float low(Svf& s, float x) const { float bp, lp; tick(s, x, bp, lp); return lp; }
    inline float high(Svf& s, float x) const { float bp, lp; tick(s, x, bp, lp); return x - k * bp - lp; }
    // unity-peak band-pass = direct * x + state: what the gyrator's feedback needs to solve without a delay
    inline float direct() const { return k * a2; }
    inline float stateOut(const Svf& s) const { return k * (a1 * s.ic1 - a2 * s.ic2); }
};

// a gyrator band in the op-amp's loop: boost = x + (G-1) BP(x); cut is its exact inverse
struct Gyrator
{
    static float one(const SvfK& c, Svf& s, float x, float gain)
    {
        float bp, lp, y;
        if (gain >= 1.f) { c.tick(s, x, bp, lp); return x + (gain - 1.f) * c.k * bp; }
        const float m = 1.f / gain - 1.f;
        y = (x - m * c.stateOut(s)) / (1.f + m * c.direct());
        c.tick(s, y, bp, lp);
        return y;
    }
    static float pair(const SvfK& c, Svf& s, const SvfK& d, Svf& t, float x, float gain)
    {
        float bp, bp2, lp;
        if (gain >= 1.f)
        {
            c.tick(s, x, bp, lp); d.tick(t, x, bp2, lp);
            return x + (gain - 1.f) * (c.k * bp + d.k * bp2);
        }
        const float m = 1.f / gain - 1.f;
        const float y = (x - m * (c.stateOut(s) + d.stateOut(t))) / (1.f + m * (c.direct() + d.direct()));
        c.tick(s, y, bp, lp); d.tick(t, y, bp2, lp);
        return y;
    }
};

// a stage running into its rails, lopsided: r u / sqrt(1 + u^2), u = x / r. Anti-aliased (first-order antiderivative,
// F = x^2 / (sqrt(1 + u^2) + 1), continuous through zero). Same side: r (u0 + u1) / (s0 + s1) exactly, no cancellation.
struct SoftClip
{
    float x0 = 0.f, s0 = 1.f, r0 = 1.f;
    inline float run(float x, float vp, float vn)
    {
        const float r = x > 0.f ? vp : vn, u = x / r, sq = std::sqrt(1.f + u * u);
        float y;
        if (r == r0) y = r * (u + x0 / r) / (sq + s0);
        else
        {
            const float dx = x - x0;
            y = std::fabs(dx) > 1e-6f ? (x * x / (sq + 1.f) - x0 * x0 / (s0 + 1.f)) / dx : 0.5f * dx;
        }
        x0 = x; s0 = sq; r0 = r;
        return y;
    }
};

struct Rng
{
    uint32_t s;
    explicit Rng(uint32_t seed) : s(seed) {}
    float next() { s ^= s << 13; s ^= s >> 17; s ^= s << 5; return (float)(s >> 8) * (1.f / 16777216.f); }
};

// ----- the engine -----------------------------------------------------------------------------------------------
class Engine
{
public:
    Engine() : rng_(0x51f7a3u)
    {
        tables_.build();
        c1_.design(0.04);
        c2_.design(0.24);
        {   // the resamplers' low-frequency group delay: the centroid of their impulse response, for the clean path
            Resampler r; double m0 = 0.0, m1 = 0.0;
            for (int n = 0; n < 512; ++n)
            {
                float u[4];
                r.up4(c1_.c, c2_.c, n ? 0.f : 1.f, u);
                const double h = r.down4(c1_.c, c2_.c, u);
                m0 += h; m1 += h * n;
            }
            dryDelay_ = clampf((float)(m1 / m0), 0.f, 30.f);
        }
        prepare(44100.f);
    }

    void prepare(float fs)
    {
        fs_ = fs > 8000.f ? fs : 44100.f;
        os_ = fs_ > 60000.f ? 2 : 4;
        fsOs_ = fs_ * (float)os_;
        kHp30_ = lpK(30.f, fsOs_); kHp45_ = lpK(45.f, fsOs_); kHp60_ = lpK(60.f, fsOs_); kHp220_ = lpK(200.f, fsOs_);
        kLp6_ = lpK(6200.f, fsOs_); kLp72_ = lpK(7200.f, fsOs_);
        kDc_ = lpK(14.f, fs_);
        envA_ = 1.f - std::exp(-1.f / (0.0002f * fs_));
        envR_ = 1.f - std::exp(-1.f / (0.012f * fs_));
        gUp_ = 1.f - std::exp(-1.f / (0.0006f * fs_));
        gDown_ = 1.f - std::exp(-1.f / (0.022f * fs_));
        holdN_ = (int)(0.035f * fs_);
        reset();
    }

    void reset()
    {
        for (Channel& c : ch_) c.reset();
        first_ = true;
        env_ = 0.f; gateGain_ = 0.f; open_ = false; hold_ = 0;
        coldN_ = 0; coldGain_ = 1.f; coldTarget_ = 1.f;
        gyroN_ = 0; gyroNow_ = 1.f; gyroTo_ = 1.f; strokeP_ = 0.f; duck_ = 1.f; fbPos_ = 0;
        rng_ = Rng(0x51f7a3u);
    }

    void set(const Settings& s) { set_ = s; }
    bool gateOpen() const { return open_; }

    void process(const float* inL, const float* inR, float* outL, float* outR, int n)
    {
        int done = 0;
        while (done < n)
        {
            const int m = std::min(kChunk, n - done);
            chunk(inL + done, inR + done, outL + done, outR + done, m);
            done += m;
        }
    }

private:
    struct Smoothed
    {
        float level, low, high, dist, rip, tight, sub, subFreq, highFreq, air, trim, custom;
        float howl, rectify, sag, gyro, stroke, cold;
    };
    struct Ramp
    {
        float v = 0.f, d = 0.f;
        void to(float from, float target, int m) { v = from; d = (target - from) / (float)m; }
        float next() { v += d; return v; }
    };
    struct Channel
    {
        Resampler wet;
        float dryLine[32] = {};
        Lp1 hpIn, hpTight, hpTight2, hp1, lp1, hp2, lp2, hp3, dc;
        SoftClip tr1, tr2, opamp;
        float x1 = 0.f; double F1 = 0.0;
        Svf air, low, mid, pre, subLp1, subLp2, wetHp1, wetHp2;
        float fb[128] = {};
        void reset()
        {
            wet.reset();
            for (float& v : dryLine) v = 0.f;
            hpIn = hpTight = hpTight2 = hp1 = lp1 = hp2 = lp2 = hp3 = dc = Lp1{};
            x1 = 0.f; F1 = 0.0;
            tr1 = tr2 = opamp = SoftClip{};
            air = low = mid = pre = subLp1 = subLp2 = wetHp1 = wetHp2 = Svf{};
            for (float& v : fb) v = 0.f;
        }
    };

    static float db(float v) { return std::pow(10.f, v * 0.05f); }

    void chunk(const float* inL, const float* inR, float* outL, float* outR, int m)
    {
        const Settings& s = set_;
        const bool bent = s.bend;
        const int wantClip = bent ? std::clamp(s.clip, 0, kNumClips - 1) : 0;

        Smoothed t;
        t.level = s.level * 0.01f;
        t.low = s.dimed ? 100.f : s.low; t.high = s.dimed ? 100.f : s.high; t.dist = s.dimed ? 1.f : s.dist * 0.01f;
        t.rip = s.rip; t.tight = s.tight; t.sub = s.sub * 0.01f; t.subFreq = s.subFreq; t.highFreq = s.highFreq;
        t.air = s.air; t.trim = s.trim; t.custom = s.custom ? 1.f : 0.f;
        t.howl = bent ? s.howl * 0.01f : 0.f; t.rectify = bent ? s.rectify * 0.01f : 0.f;
        t.sag = bent ? s.sag * 0.01f : 0.f; t.gyro = bent ? s.gyro * 0.01f : 0.f;
        t.stroke = bent ? s.stroke * 0.01f : 0.f; t.cold = bent ? s.cold * 0.01f : 0.f;

        if (first_) { cur_ = t; clip_ = wantClip; duck_ = 1.f; curveRip_ = -1.f; engageG_ = s.engage ? 1.f : 0.f; }
        const float k = first_ ? 1.f : 1.f - std::exp(-(float)m / (0.014f * fs_));
        float* c = &cur_.level;
        const float* tg = &t.level;
        for (int i = 0; i < (int)(sizeof(Smoothed) / sizeof(float)); ++i)
        {
            c[i] += k * (tg[i] - c[i]);
            if (std::fabs(tg[i] - c[i]) < 1e-3f) c[i] = tg[i];
        }

        // a diode swap happens behind a short fade so it never clicks
        float duckTo = 1.f;
        bool newCurve = false;
        if (wantClip != clip_)
        {
            if (duck_ <= 0.001f) { clip_ = wantClip; newCurve = true; }
            else duckTo = 0.f;
        }
        const float duckStep = (float)m / (0.006f * fs_);
        const float duckNext = duckTo >= duck_ ? std::min(1.f, duck_ + duckStep) : std::max(0.f, duck_ - duckStep);

        if (newCurve || cur_.rip != curveRip_)
        {
            curveRip_ = cur_.rip;
            curve_.set(tables_, clip_, cur_.rip * 0.01f);
            for (Channel& ch : ch_) ch.F1 = curve_.integral(ch.x1);
        }

        // DIST: the drive into the first transistor, and a little more loop gain at the top of the pot
        const float d = cur_.dist, cu = cur_.custom;
        const float g1 = 15.8f * db(-28.f * (1.f - d)) * (1.f + 0.6f * cu);
        const float g2 = 11.2f;
        const float opG = 2.5f + 3.2f * d * d * d + 1.5f * cu;
        const float kTight = lpK(tightHz(cur_.tight), fsOs_);

        // the gyrators
        float gyro = 1.f;
        if (cur_.gyro > 0.f)
        {
            if (gyroN_ <= 0) { gyroTo_ = std::pow(2.f, cur_.gyro * 1.6f * (rng_.next() - 0.5f)); gyroN_ = (int)(fs_ * (0.03f + 0.18f * rng_.next())); }
            gyroN_ -= m;
            gyroNow_ += 0.06f * (gyroTo_ - gyroNow_);
            gyro = gyroNow_;
        }
        else { gyroNow_ = gyroTo_ = 1.f; gyroN_ = 0; }
        SvfK kLow, kMid, kPre, kAir, kSubK;
        const float hr = highRatio(cur_.highFreq) * gyro;
        kLow.set(kLowHz / gyro, kLowQ, fs_);
        kMid.set(kMidHz * hr, kMidQ, fs_);
        kPre.set(kPreHz * hr, kPreQ, fs_);
        kAir.set(airHz(cur_.air), 0.707f, fs_);
        kSubK.set(cur_.subFreq, 0.707f, fs_);
        const float lowDb = eqDb(cur_.low), highDb = eqDb(cur_.high);
        const float gLow = db(lowDb), gHigh = db(highDb);

        // make-up: keep the loudness roughly where it is while DIST and the EQ move (measured, tests/dsp_test.cpp)
        const float comp = -0.46f * std::max(0.f, lowDb) - 0.60f * std::max(0.f, highDb) - 0.18f * std::min(0.f, lowDb)
                           - 0.14f * std::min(0.f, highDb) + 6.0f * (1.f - d) * (1.f - d) - 1.2f * cu
                           + 3.5f * std::max(0.f, cur_.rip * 0.01f - 0.4f);
        static const float kClipTrim[kNumClips] = { 1.f, 0.42f, 2.0f };
        const float outScale = 0.56f * db(comp) * kClipTrim[clip_];
        const float vol = 4.f * cur_.level * cur_.level;
        const float trim = db(cur_.trim);
        const float sub = cur_.sub;

        const float thr = db(-72.f + 0.48f * s.gate);
        const bool gateOn = s.gate >= 0.5f;

        Ramp rOut, rVol, rTrim, rEng, rDuck;
        if (first_) { outG_ = outScale; volG_ = vol; trimG_ = trim; }
        rOut.to(outG_, outScale, m); outG_ = outScale;
        rVol.to(volG_, vol, m); volG_ = vol;
        rTrim.to(trimG_, trim, m); trimG_ = trim;
        const float eStep = (float)m / (0.008f * fs_);
        const float eNext = s.engage ? std::min(1.f, engageG_ + eStep) : std::max(0.f, engageG_ - eStep);
        rEng.to(engageG_, eNext, m); engageG_ = eNext;
        rDuck.to(duck_, duckNext, m); duck_ = duckNext;

        // bends, per chunk
        if (bent && cur_.cold > 0.f)
        {
            if (coldN_ <= 0)
            {
                const bool drop = rng_.next() < cur_.cold * 0.45f;
                coldTarget_ = drop ? 0.08f * rng_.next() : 1.f;
                coldN_ = (int)(fs_ * (drop ? 0.008f + 0.05f * rng_.next() : 0.03f + 0.12f * rng_.next()));
            }
            coldN_ -= m;
        }
        else { coldTarget_ = 1.f; coldN_ = 0; if (!bent) coldGain_ = 1.f; }
        const float coldK = 1.f - std::exp(-1.f / (0.002f * fs_));
        const int fbDelay = 97;

        const bool needSub = sub > 0.f;
        const float* ins[2] = { inL, inR };
        float* outs[2] = { outL, outR };
        const int os = os_;
        for (int i = 0; i < m; ++i)
        {
            float x[2] = { ins[0][i], ins[1][i] };
            const float dryOut[2] = { x[0], x[1] };
            for (int ch = 0; ch < 2; ++ch) if (!(std::fabs(x[ch]) < 100.f)) x[ch] = 0.f;      // NaN / inf guard

            const float key = std::max(std::fabs(x[0]), std::fabs(x[1]));
            env_ += (key > env_ ? envA_ : envR_) * (key - env_);
            if (env_ < 1e-12f) env_ = 0.f;
            // the gate: opens above the threshold, closes 6 dB below it after a short hold
            if (env_ > thr) { open_ = true; hold_ = holdN_; }
            else if (env_ < 0.5f * thr) { if (hold_ > 0) --hold_; else open_ = false; }
            const float gTo = (open_ || !gateOn) ? 1.f : 0.f;
            if (first_ && i == 0) gateGain_ = gateOn ? 0.f : 1.f;
            gateGain_ += (gTo > gateGain_ ? gUp_ : gDown_) * (gTo - gateGain_);
            if (gateGain_ < 1e-5f) gateGain_ = 0.f;

            const float oc = rOut.next(), vl = rVol.next(), tr = rTrim.next(), eng = rEng.next(), dk = rDuck.next();

            float rail = 1.f, chop = 1.f;
            if (bent)
            {
                rail = 1.f - cur_.sag * (0.35f + 0.35f * std::min(1.f, env_ * 5.f));
                if (cur_.stroke > 0.f)
                {
                    strokeP_ += (19.f + 55.f * std::min(1.f, env_ * 2.5f)) / fs_;      // the motor revs with the playing
                    if (strokeP_ >= 1.f) strokeP_ -= 1.f;
                    const float tri = 1.f - std::fabs(2.f * strokeP_ - 1.f);
                    chop = 1.f - cur_.stroke * tri * tri * (3.f - 2.f * tri);
                }
                coldGain_ += coldK * (coldTarget_ - coldGain_);
            }

            float up[2][4] = {}, dn[2][4] = {};
            const float dith = (i & 1) ? 1e-18f : -1e-18f;
            for (int ch = 0; ch < 2; ++ch)
            {
                Channel& C = ch_[ch];
                float in = x[ch] * kVin;
                if (bent && cur_.howl > 0.f)
                {
                    const float f = C.fb[(fbPos_ - fbDelay) & 127];
                    in += cur_.howl * cur_.howl * 0.05f * f / (1.f + std::fabs(f));
                }
                if (os == 4) C.wet.up4(c1_.c, c2_.c, in + dith, up[ch]);
                else C.wet.u1.up(c1_.c, in + dith, up[ch][0], up[ch][1]);
            }
            // both channels are stepped together: their recursions are independent, so the processor can overlap them
            const float kHp2 = kHp60_ + cu * (kHp220_ - kHp60_);
            for (int j = 0; j < os; ++j)
                for (int ch = 0; ch < 2; ++ch)
                {
                    Channel& C = ch_[ch];
                    float v = up[ch][j] - C.hpIn.run(kHp30_, up[ch][j]);
                    v -= C.hpTight.run(kTight, v);
                    v -= C.hpTight2.run(kTight, v);
                    float a = C.tr1.run(v * g1, 3.0f * rail, 4.0f * rail);
                    a -= C.hp1.run(kHp45_, a);
                    float b = C.lp1.run(kLp6_, C.tr2.run(a * g2, 3.4f * rail, 2.7f * rail));
                    if (bent && cur_.rectify > 0.f) b += cur_.rectify * (std::fabs(b) - b);
                    b -= C.hp2.run(kHp2, b);
                    // the op-amp: the signal itself plus what the feedback diodes let through, 2 one way and 1 the other
                    float o = b + C.opamp.run(b * (opG - 1.f), 1.15f, 0.6f);
                    o = C.lp2.run(kLp72_, o);
                    o -= C.hp3.run(kHp30_, o);
                    // germanium in series, then diodes to ground, anti-aliased the same way from the table
                    const float o1 = clampf(o, -kVmax, kVmax - 0.01f);
                    const double F = curve_.integral(o1);
                    const float dx = o1 - C.x1;
                    dn[ch][j] = std::fabs(dx) > 2e-4f ? (float)(F - C.F1) / dx : curve_.at(0.5f * (o1 + C.x1));
                    C.x1 = o1; C.F1 = F;
                }

            for (int ch = 0; ch < 2; ++ch)
            {
                Channel& C = ch_[ch];
                float y = os == 4 ? C.wet.down4(c1_.c, c2_.c, dn[ch]) : C.wet.d1.down(c1_.c, dn[ch][0], dn[ch][1]);
                y = kAir.low(C.air, y);
                y -= C.dc.run(kDc_, y);
                y = Gyrator::one(kLow, C.low, y, gLow);
                y = Gyrator::pair(kMid, C.mid, kPre, C.pre, y, gHigh);
                y *= oc;
                C.fb[fbPos_ & 127] = y * 4.f;
                float wet = y * gateGain_;
                if (bent) wet *= chop * coldGain_;

                // SUB BLEND: the fuzz gives up its lows to the clean signal, delayed to stay in step with the resampling filters
                C.dryLine[dryPos_] = x[ch];
                if (needSub)
                {
                    const int d0 = (int)dryDelay_;
                    const float fr = dryDelay_ - (float)d0;
                    const float cl = C.dryLine[(dryPos_ - d0) & 31] * (1.f - fr) + C.dryLine[(dryPos_ - d0 - 1) & 31] * fr;
                    const float lo = kSubK.low(C.subLp2, kSubK.low(C.subLp1, cl));
                    const float hi = kSubK.high(C.wetHp2, kSubK.high(C.wetHp1, wet));
                    wet += sub * (hi - wet) + sub * lo;
                }

                float v = wet * vl * tr;
                const float av = std::fabs(v);
                if (av > 0.66f) { const float e = av - 0.66f; v = (v > 0.f ? 1.f : -1.f) * (0.66f + 0.22f * e / (e + 0.22f)); }
                v *= dk;
                if (eng >= 0.9999f) outs[ch][i] = v;
                else if (eng <= 0.0001f) outs[ch][i] = dryOut[ch];                      // bypass: the input, bit for bit
                else { const float dr = std::fabs(dryOut[ch]) < 100.f ? dryOut[ch] : 0.f; outs[ch][i] = dr + eng * (v - dr); }
            }
            fbPos_ = (fbPos_ + 1) & 127;
            dryPos_ = (dryPos_ + 1) & 31;
        }
        if (!needSub) for (Channel& C : ch_) { C.subLp1.reset(); C.subLp2.reset(); C.wetHp1.reset(); C.wetHp2.reset(); }
        first_ = false;
    }

    DiodeTables tables_;
    Curve curve_{};
    HalfBandCoefs<kN1> c1_;
    HalfBandCoefs<kN2> c2_;
    Channel ch_[2];
    Settings set_;
    Smoothed cur_{};
    bool first_ = true, open_ = false;
    int clip_ = 0, os_ = 4, fbPos_ = 0, coldN_ = 0, gyroN_ = 0, dryPos_ = 0, hold_ = 0, holdN_ = 1500;
    float dryDelay_ = 0.f;
    float fs_ = 44100.f, fsOs_ = 176400.f, curveRip_ = -1.f;
    float kHp30_ = 0.f, kHp45_ = 0.f, kHp60_ = 0.f, kHp220_ = 0.f, kLp6_ = 0.f, kLp72_ = 0.f, kDc_ = 0.f;
    float envA_ = 0.1f, envR_ = 0.002f, gUp_ = 0.04f, gDown_ = 0.001f;
    float env_ = 0.f, gateGain_ = 0.f, coldGain_ = 1.f, coldTarget_ = 1.f, duck_ = 1.f;
    float gyroNow_ = 1.f, gyroTo_ = 1.f, strokeP_ = 0.f;
    float outG_ = 0.f, volG_ = 0.f, trimG_ = 1.f, engageG_ = 1.f;
    Rng rng_;
};

}  // namespace cs
