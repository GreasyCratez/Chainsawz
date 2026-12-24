// saw_params.h - Chainsawz parameter list.
//
// SPDX-License-Identifier: MIT
//
// PARAMETER ORDER IS FROZEN once released (saved projects, the skin and the Q-Links depend on it). Only ever append.

#pragma once

namespace cs {

enum P
{
    kTrim,                                           // ours: output trim in dB (the host nudges parameter 0: harmless)
    // --- the pedal face, left to right, then the footswitch -------------------------------------------------------
    kLevel, kLow, kHigh, kDist, kEngage,
    // --- the control deck (ours) ------------------------------------------------------------------------------------
    kDimed, kMode, kRip, kTight, kGate, kSub, kSubFreq, kHighFreq, kAir,
    // --- BENT --------------------------------------------------------------------------------------------------------
    kBHowl, kBRectify, kBSag, kBGyro, kBStroke, kBCold, kBClip, kBend,
    kNumParams
};

constexpr int kNumClips = 3;                         // Si (stock), LED, Ge

}  // namespace cs
