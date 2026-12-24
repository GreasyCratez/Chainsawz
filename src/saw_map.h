// saw_map.h - Chainsawz: parameter values -> engine settings, and the factory programs. Shared with the tests.
//
// SPDX-License-Identifier: MIT

#pragma once

#include "saw_engine.h"
#include "saw_params.h"

#include <vector>

namespace cs {

// plain defaults, in parameter order
constexpr float kDef[kNumParams] = {
    0.f,                                             // Out Trim dB
    50.f, 72.f, 72.f, 78.f, 1.f,                     // Level, Low, High, Dist, Engage
    0.f, 0.f, 40.f, 15.f, 30.f, 0.f, 130.f, 50.f, 60.f,   // Dimed, Mode, Rip, Tight, Gate, Sub, Sub Freq, High Freq, Air
    0.f, 0.f, 0.f, 0.f, 0.f, 0.f, 0.f, 0.f,          // bends, Clip, Bend
};

inline Settings toSettings(const float* v)
{
    Settings s;
    s.trim = v[kTrim]; s.level = v[kLevel]; s.low = v[kLow]; s.high = v[kHigh]; s.dist = v[kDist];
    s.engage = v[kEngage] >= 0.5f; s.dimed = v[kDimed] >= 0.5f; s.custom = v[kMode] >= 0.5f;
    s.rip = v[kRip]; s.tight = v[kTight]; s.gate = v[kGate]; s.sub = v[kSub]; s.subFreq = v[kSubFreq];
    s.highFreq = v[kHighFreq]; s.air = v[kAir];
    s.howl = v[kBHowl]; s.rectify = v[kBRectify]; s.sag = v[kBSag]; s.gyro = v[kBGyro]; s.stroke = v[kBStroke];
    s.cold = v[kBCold]; s.clip = (int)(v[kBClip] + 0.5f); s.bend = v[kBend] >= 0.5f;
    return s;
}

struct KV { int p; float v; };
struct ProgDef { const char* name; std::vector<KV> kv; };

inline const std::vector<ProgDef>& programs()
{
    static const std::vector<ProgDef> k = {
        { "Init", {} },
        { "Death Saw",        { { kDimed, 1 }, { kGate, 34 } } },
        { "Drum Bus Crush",   { { kDist, 45 }, { kLow, 70 }, { kHigh, 62 }, { kSub, 70 }, { kSubFreq, 120 }, { kGate, 26 }, { kRip, 25 }, { kAir, 58 } } },
        { "808 Shredder",     { { kLevel, 46 }, { kDist, 72 }, { kLow, 60 }, { kHigh, 82 }, { kSub, 100 }, { kSubFreq, 110 }, { kTight, 0 }, { kGate, 24 } } },
        { "Bass Rumble Saw",  { { kDist, 66 }, { kLow, 66 }, { kHigh, 70 }, { kSub, 80 }, { kSubFreq, 180 }, { kRip, 30 } } },
        { "Synth Swarm",      { { kLevel, 43.5f }, { kDist, 92 }, { kLow, 58 }, { kHigh, 90 }, { kHighFreq, 62 }, { kGate, 18 }, { kRip, 20 }, { kAir, 70 } } },
        { "Warehouse Kick",   { { kLevel, 45 }, { kDist, 52 }, { kLow, 82 }, { kHigh, 55 }, { kRip, 12 }, { kSub, 45 }, { kSubFreq, 90 }, { kAir, 46 } } },
        { "Torn Cone",        { { kDist, 42 }, { kRip, 92 }, { kHigh, 68 }, { kGate, 38 } } },
        { "Hornet Lead",      { { kLevel, 43 }, { kDist, 84 }, { kLow, 40 }, { kHigh, 88 }, { kHighFreq, 72 }, { kTight, 45 }, { kMode, 1 } } },
        { "Mud Tide",         { { kLevel, 38 }, { kDist, 70 }, { kLow, 74 }, { kHigh, 42 }, { kAir, 30 }, { kHighFreq, 34 } } },
        { "Tight Chug",       { { kMode, 1 }, { kDist, 80 }, { kTight, 58 }, { kGate, 52 }, { kLow, 68 }, { kHigh, 78 } } },
        { "Dusty Break",      { { kLevel, 47 }, { kDist, 24 }, { kLow, 62 }, { kHigh, 58 }, { kSub, 55 }, { kRip, 18 }, { kAir, 34 } } },
        { "Keys Through Saw", { { kLevel, 46 }, { kDist, 40 }, { kLow, 55 }, { kHigh, 66 }, { kRip, 8 }, { kSub, 40 }, { kSubFreq, 220 }, { kGate, 22 } } },
        { "Bent: Two Stroke",   { { kBend, 1 }, { kDist, 80 }, { kBStroke, 75 }, { kGate, 32 } } },
        { "Bent: Gyro Drift",   { { kBend, 1 }, { kDist, 70 }, { kHigh, 92 }, { kBGyro, 80 }, { kBRectify, 30 } } },
        { "Bent: Patched Back", { { kBend, 1 }, { kDist, 55 }, { kBHowl, 55 }, { kBClip, 1 }, { kGate, 36 } } },
        { "Bent: Dying Battery", { { kBend, 1 }, { kDist, 70 }, { kBSag, 68 }, { kBCold, 45 }, { kBClip, 2 } } },
    };
    return k;
}

inline void programValues(const ProgDef& p, float* v)
{
    for (int i = 0; i < kNumParams; ++i) v[i] = kDef[i];
    for (const KV& x : p.kv) v[x.p] = x.v;
}

}  // namespace cs
