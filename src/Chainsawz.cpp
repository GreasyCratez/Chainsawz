// Chainsawz.cpp - Chainsawz: the Swedish buzz-saw distortion, stage by stage, for standalone MPCs.
//
// SPDX-License-Identifier: MIT
//
// The DSP lives in src/saw_engine.h (signal flow at the top), the parameter list in src/saw_params.h, the programs in
// src/saw_map.h. Threads: no host calls, no threads of ours, prepare()/reset() only raise a flag.
// Latency is reported as 0: the resampling filters are allpass pairs (a few samples).

#include "mpc_plugin.h"
#include "gc_preset_report.h"
#include "saw_engine.h"
#include "saw_map.h"
#include "saw_params.h"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <memory>
#include <string>
#include <vector>

using namespace cs;

class Chainsawz : public mpc::Plugin
{
public:
    Chainsawz() : mpc::Plugin(makeInfo()), engine_(new Engine())
    {
        using namespace mpc;
        auto pot = [&](const char* id, const char* name, int idx) { addParam(floatParam(id, name, 0.0f, 100.0f, kDef[idx], "", 1)); };
        auto sw = [&](const char* id, const char* name, int idx) { addParam(boolParam(id, name, kDef[idx] >= 0.5f)); };
        addParam(floatParam("trim", "Out Trim", -24.0f, 12.0f, kDef[kTrim], "dB", 1));   // output trim (host may nudge it)
        pot("level", "Level", kLevel);           // the pedal's output
        pot("low", "Low", kLow);                 // colour mix L: the 87 Hz gyrator
        pot("high", "High", kHigh);              // colour mix H: the 958 + 1278 Hz gyrators
        pot("dist", "Dist", kDist);              // drive
        sw("engage", "Engage", kEngage);         // treadle, true bypass
        sw("dimed", "Dimed", kDimed);            // Low, High and Dist all at maximum
        addParam(choiceParam("mode", "Mode", { "'83", "Custom" }, 0));
        pot("rip", "Rip", kRip);                 // how much germanium crossover
        pot("tight", "Tight", kTight);           // high-pass before the gain
        pot("gate", "Gate", kGate);              // 0 = off
        pot("sub", "Sub Blend", kSub);           // clean low end under the fuzz
        addParam(floatParam("subfreq", "Sub Freq", 50.0f, 300.0f, kDef[kSubFreq], "Hz", 0));
        pot("highfreq", "High Freq", kHighFreq); // moves the 1 kHz pair
        pot("air", "Air", kAir);                 // fizz low-pass
        pot("b_howl", "Howl", kBHowl);           // output patched back to the input
        pot("b_rectify", "Rectify", kBRectify);  // a diode across the second transistor: octave spit
        pot("b_sag", "Sag", kBSag);              // starved, sagging supply
        pot("b_gyro", "Gyro", kBGyro);           // the gyrators wander
        pot("b_stroke", "2 Stroke", kBStroke);   // a motor chopping the sound, revving with the playing
        pot("b_cold", "Cold Jt", kBCold);        // cold solder joint: drop-outs
        addParam(choiceParam("b_clip", "Clip", { "Si", "LED", "Ge" }, 0));
        sw("b_bend", "Bend", kBend);
        if (numParams() != kNumParams) mpc::log("Chainsawz: parameter count mismatch");
        addPrograms();
    }

    void prepare(double sampleRate, int) override
    {
        pendingFs_.store(sampleRate > 1000.0 ? sampleRate : 44100.0, std::memory_order_release);
        resetPending_.store(true, std::memory_order_release);
    }

    void reset() override { resetPending_.store(true, std::memory_order_release); }

    void process(mpc::ProcessContext& ctx) override
    {
        const double newFs = pendingFs_.exchange(0.0, std::memory_order_acq_rel);
        if (newFs > 0.0) { engine_->prepare((float)newFs); resetPending_.store(true); }
        float v[kNumParams];
        for (int i = 0; i < kNumParams; ++i) v[i] = param(i).toPlain(getNormalised(i));
        engine_->set(toSettings(v));
        if (resetPending_.exchange(false, std::memory_order_acq_rel)) engine_->reset();
        const float* inL = ctx.inputs[0];
        const float* inR = ctx.numInputs > 1 ? ctx.inputs[1] : ctx.inputs[0];
        float* outL = ctx.outputs[0];
        float* outR = ctx.numOutputs > 1 ? ctx.outputs[1] : ctx.outputs[0];
        engine_->process(inL, inR, outL, outR, ctx.numFrames);
    }

    bool formatValue(int index, float v, std::string& out) override
    {
        char buf[40];
        switch (index)
        {
            case kTrim:
                std::snprintf(buf, sizeof buf, "%+.1f", (double)v); out = buf; return true;      // the host adds "dB"
            case kLevel: case kDist:
            {
                const int mins = (int)std::lround(std::clamp(v, 0.0f, 100.0f) * 6.0f);
                int h = 7 + mins / 60;
                const int m = mins % 60;
                if (h > 12) h -= 12;
                std::snprintf(buf, sizeof buf, "%d:%02d", h, m);
                out = buf; return true;
            }
            case kLow: case kHigh:
            {
                const float d = eqDb(v);
                if (std::fabs(d) < 0.2f) { out = "Flat"; return true; }
                std::snprintf(buf, sizeof buf, "%+.0f dB", (double)d); out = buf; return true;
            }
            case kRip:
                if (v < 0.5f) { out = "Off"; return true; }
                std::snprintf(buf, sizeof buf, "%d %%", (int)std::lround(v)); out = buf; return true;
            case kGate:
                if (v < 0.5f) { out = "Off"; return true; }
                std::snprintf(buf, sizeof buf, "%d dB", (int)std::lround(-72.f + 0.48f * v)); out = buf; return true;
            case kTight:
                std::snprintf(buf, sizeof buf, "%d Hz", (int)std::lround(tightHz(v))); out = buf; return true;
            case kSub: case kBHowl: case kBRectify: case kBSag: case kBGyro: case kBStroke: case kBCold:
                if (v < 0.5f) { out = "Off"; return true; }
                std::snprintf(buf, sizeof buf, "%d %%", (int)std::lround(v)); out = buf; return true;
            case kHighFreq:
                std::snprintf(buf, sizeof buf, "%.2f kHz", (double)(kMidHz * highRatio(v) * 0.001f)); out = buf; return true;
            case kAir:
                std::snprintf(buf, sizeof buf, "%.1f kHz", (double)(airHz(v) * 0.001f)); out = buf; return true;
            default: break;
        }
        return false;
    }

private:
    static mpc::PluginInfo makeInfo()
    {
        mpc::PluginInfo i;
        i.name = "Chainsawz";
        i.vendor = "GreasyCratez";
        i.uniqueId = MPC_FOURCC('C', 'h', 's', 'w');   // == "uid" in plugin.json
        i.version = 1000;
        i.isInstrument = false;
        i.numInputs = 2;
        i.numOutputs = 2;
        i.sendsMidi = false;
        i.wantsMidi = false;
        i.tailSamples = 0;
        return i;
    }

    void addPrograms()
    {
        for (const ProgDef& pd : programs())
        {
            float v[kNumParams];
            programValues(pd, v);
            addProgram(pd.name, std::vector<float>(v, v + kNumParams));
        }
    }

    std::unique_ptr<Engine> engine_;          // the diode tables are too big for the stack
    std::atomic<double> pendingFs_{ 0.0 };
    std::atomic<bool> resetPending_{ true };
};

GC_PLUGIN_ENTRY(Chainsawz)
