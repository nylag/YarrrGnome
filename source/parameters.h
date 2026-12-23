#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <string>

namespace yarrrgnome {

using ParamID = uint32_t;

enum WaveShape : int {
    kSine = 0,
    kTriangle = 1,
    kSaw = 2,
    kSquare = 3,
    kRevSaw = 4,
    kSuperSaw = 5,
    kCustom = 6,          // user-drawn cycle, one independent slot per generator
    kNumShapes = 7
};

// Built-in additive shapes in the bank (everything before the drawable Custom slot).
constexpr int kNumBuiltinShapes = 6;

// User-drawn custom cycle: one period at 512 samples (up to 255 harmonics).
constexpr int kCustomCycleSize = 512;
using CustomCycle = std::array<float, kCustomCycleSize>;

inline CustomCycle defaultCustomCycle() {
    constexpr double kTwoPi = 6.28318530717958647692;
    CustomCycle cycle{};
    for (int i = 0; i < kCustomCycleSize; ++i) {
        cycle[i] = static_cast<float>(std::sin(kTwoPi * static_cast<double>(i) /
                                                static_cast<double>(kCustomCycleSize)));
    }
    return cycle;
}

enum FilterType : int {
    kLowPass = 0,
    kHighPass = 1,
    kBandPass = 2,
    kNumFilterTypes = 3
};

enum OutputShapeMode : int {
    kOutSoft = 0,
    kOutHard = 1,
    kOutFold = 2,
    kNumOutputShapes = 3
};

// Number of downsampled mono samples sent from the processor to the editor
// for the real-time output oscilloscope (display only, not a parameter).
constexpr int kScopeSamples = 256;

enum ParamIDs : ParamID {
    // Generator A
    pAStartShape = 0,
    pAEndShape,
    pAMorph,
    pAPhase,

    // Generator B
    pBStartShape,
    pBEndShape,
    pBMorph,
    pBPhase,

    // Mix
    pBalance,

    // Global pitch / unison
    pCoarse,
    pFine,
    pUnison,
    pUnisonDetune,

    // Amp ADSR
    pAmpAttack,
    pAmpDecay,
    pAmpSustain,
    pAmpRelease,

    // Filter
    pFilterType,
    pFilterCutoff,
    pFilterResonance,
    pFilterEnvAmount,
    pFilterKeyTrack,
    pFilterAttack,
    pFilterDecay,
    pFilterSustain,
    pFilterRelease,

    // LFO 1
    pLfo1Rate,
    pLfo1Shape,
    pLfo1TempoSync,
    pLfo1ToPitch,
    pLfo1ToCutoff,
    pLfo1ToAmp,
    pLfo1ToMorphA,
    pLfo1ToMorphB,
    pLfo1ToBalance,

    // LFO 2
    pLfo2Rate,
    pLfo2Shape,
    pLfo2TempoSync,
    pLfo2ToPitch,
    pLfo2ToCutoff,
    pLfo2ToAmp,
    pLfo2ToMorphA,
    pLfo2ToMorphB,
    pLfo2ToBalance,

    // Global
    pVelToAmp,
    pVelToCutoff,
    pMasterVolume,
    pModWheel,
    pPitchBend,

    // Per-generator silence gap between completed wave cycles (0..1 cycle)
    pABlank,
    pBBlank,

    // Filter key tracking polarity
    pFilterKeyTrackInvert,

    // Output stage wave shaper (end of chain)
    pOutputDrive,
    pOutputShape,

    // Output stage switchable hard limiter (final brickwall ceiling)
    pOutputLimiter,

    kNumParams
};

enum ParamUnit : int {
    kUnitGeneric = 0,
    kUnitPercent,
    kUnitDegrees,
    kUnitSemitones,
    kUnitCents,
    kUnitMilliseconds,
    kUnitHertz,
    kUnitOctaves,
    kUnitVoices,
    kUnitEnum
};

struct ParamInfo {
    const char* name;
    const char* shortName;
    const char* group;
    ParamUnit unit;
    double minPlain;
    double maxPlain;
    double defaultPlain;
    bool isDiscrete;   // integer values, no smoothing
    bool isLog;        // logarithmic normalized mapping (for Hz / rate)
    int numSteps;      // for enums / discrete integer params, 0 = no steps
};

inline const ParamInfo& paramInfo(ParamID id) {
    static constexpr ParamInfo infos[kNumParams] = {
        // Generator A
        {"A Start Shape",   "A Start",   "Generator A", kUnitEnum,       0,   6,   0,    true,  false, 7},
        {"A End Shape",     "A End",     "Generator A", kUnitEnum,       0,   6,   2,    true,  false, 7},
        {"A Morph",         "A Morph",   "Generator A", kUnitPercent,    0,   1,   0,    false, false, 0},
        {"A Start Phase",   "A Phase",   "Generator A", kUnitDegrees,    0,   360, 0,    true,  false, 0},

        // Generator B
        {"B Start Shape",   "B Start",   "Generator B", kUnitEnum,       0,   6,   1,    true,  false, 7},
        {"B End Shape",     "B End",     "Generator B", kUnitEnum,       0,   6,   3,    true,  false, 7},
        {"B Morph",         "B Morph",   "Generator B", kUnitPercent,    0,   1,   0,    false, false, 0},
        {"B Start Phase",   "B Phase",   "Generator B", kUnitDegrees,    0,   360, 0,    true,  false, 0},

        // Mix
        {"A/B Balance",     "A/B Bal",   "Oscillator",  kUnitPercent,    0,   1,   0.5,  false, false, 0},

        // Pitch / unison
        {"Coarse",          "Coarse",    "Oscillator",  kUnitSemitones, -24,  24,  0,    true,  false, 0},
        {"Fine",            "Fine",      "Oscillator",  kUnitCents,    -100, 100, 0,    true,  false, 0},
        {"Unison Voices",   "Unison",    "Oscillator",  kUnitVoices,     1,   4,   1,    true,  false, 0},
        {"Unison Detune",   "Spread",    "Oscillator",  kUnitCents,      0,   50,  8,    false, false, 0},

        // Amp ADSR
        {"Amp Attack",      "A Att",     "Amp Envelope", kUnitMilliseconds, 0, 2000, 5,   false, false, 0},
        {"Amp Decay",       "A Dec",     "Amp Envelope", kUnitMilliseconds, 0, 4000, 200, false, false, 0},
        {"Amp Sustain",     "A Sus",     "Amp Envelope", kUnitPercent,      0, 1,    0.7, false, false, 0},
        {"Amp Release",     "A Rel",     "Amp Envelope", kUnitMilliseconds, 0, 5000, 300, false, false, 0},

        // Filter
        {"Filter Type",     "F Type",    "Filter",      kUnitEnum,       0,      2,      0,    true,  false, 3},
        {"Filter Cutoff",   "Cutoff",    "Filter",      kUnitHertz,      20,     20000,  8000, false, true,  0},
        {"Filter Resonance","Reso",      "Filter",      kUnitGeneric,    0.5,    20,     0.7,  false, false, 0},
        {"Filter Env Amt",  "F Env Amt", "Filter",      kUnitOctaves,   -4,      4,      1.0,  false, false, 0},
        {"Filter Key Track","Key Trk",   "Filter",      kUnitPercent,    0,      1,      0.2,  false, false, 0},
        {"Filter Attack",   "F Att",     "Filter",      kUnitMilliseconds, 0,    4000,   10,   false, false, 0},
        {"Filter Decay",    "F Dec",     "Filter",      kUnitMilliseconds, 0,    4000,   500,  false, false, 0},
        {"Filter Sustain",  "F Sus",     "Filter",      kUnitPercent,    0,      1,      0.2,  false, false, 0},
        {"Filter Release",  "F Rel",     "Filter",      kUnitMilliseconds, 0,    5000,   400,  false, false, 0},

        // LFO 1
        {"LFO 1 Rate",      "L1 Rate",   "LFO 1", kUnitHertz,     0.05, 30,   4,   false, true,  0},
        {"LFO 1 Shape",     "L1 Shape",  "LFO 1", kUnitEnum,      0,    3,    0,   true,  false, 4},
        {"LFO 1 Tempo Sync","L1 Sync",   "LFO 1", kUnitGeneric,   0,    1,    0,   true,  false, 2},
        {"LFO 1 -> Pitch",  "L1 Pitch",  "LFO 1", kUnitCents,    -100, 100,   0,   false, false, 0},
        {"LFO 1 -> Cutoff", "L1 Cutoff", "LFO 1", kUnitOctaves,  -4,   4,     0,   false, false, 0},
        {"LFO 1 -> Amp",    "L1 Amp",    "LFO 1", kUnitPercent,   0,    1,     0,   false, false, 0},
        {"LFO 1 -> Morph A","L1 Mor A",  "LFO 1", kUnitGeneric,  -1,   1,     0,   false, false, 0},
        {"LFO 1 -> Morph B","L1 Mor B",  "LFO 1", kUnitGeneric,  -1,   1,     0,   false, false, 0},
        {"LFO 1 -> Balance","L1 Bal",    "LFO 1", kUnitGeneric,  -1,   1,     0,   false, false, 0},

        // LFO 2
        {"LFO 2 Rate",      "L2 Rate",   "LFO 2", kUnitHertz,     0.05, 30,   1.5, false, true,  0},
        {"LFO 2 Shape",     "L2 Shape",  "LFO 2", kUnitEnum,      0,    3,    0,   true,  false, 4},
        {"LFO 2 Tempo Sync","L2 Sync",   "LFO 2", kUnitGeneric,   0,    1,    0,   true,  false, 2},
        {"LFO 2 -> Pitch",  "L2 Pitch",  "LFO 2", kUnitCents,    -100, 100,   0,   false, false, 0},
        {"LFO 2 -> Cutoff", "L2 Cutoff", "LFO 2", kUnitOctaves,  -4,   4,     0,   false, false, 0},
        {"LFO 2 -> Amp",    "L2 Amp",    "LFO 2", kUnitPercent,   0,    1,     0,   false, false, 0},
        {"LFO 2 -> Morph A","L2 Mor A",  "LFO 2", kUnitGeneric,  -1,   1,     0,   false, false, 0},
        {"LFO 2 -> Morph B","L2 Mor B",  "LFO 2", kUnitGeneric,  -1,   1,     0,   false, false, 0},
        {"LFO 2 -> Balance","L2 Bal",    "LFO 2", kUnitGeneric,  -1,   1,     0,   false, false, 0},

        // Global
        {"Velocity -> Amp",     "Vel Amp",    "Global", kUnitPercent,  0,   1,  0.5, false, false, 0},
        {"Velocity -> Cutoff",  "Vel Cutoff", "Global", kUnitOctaves, -4,  4,  0.5, false, false, 0},
        {"Master Volume",       "Master",     "Global", kUnitPercent,  0,   1,  0.7, false, false, 0},
        {"Mod Wheel (LFO Depth)","Mod Wheel", "Global", kUnitPercent,  0,   1,  0,   false, false, 0},
        {"Pitch Bend",          "P Bend",    "Global", kUnitPercent,  0,   1,  0.5, false, false, 0},

        // Blank gaps between wave cycles
        {"A Blank Gap",         "A Blank",   "Generator A", kUnitPercent, 0, 1, 0, false, false, 0},
        {"B Blank Gap",         "B Blank",   "Generator B", kUnitPercent, 0, 1, 0, false, false, 0},

        // Filter key tracking invert switch
        {"Filter Key Track Invert", "KT Invert", "Filter", kUnitGeneric, 0, 1, 0, true, false, 2},

        // Output stage wave shaper
        {"Output Drive",        "Drive",     "Global", kUnitPercent, 0, 1, 0, false, false, 0},
        {"Output Shape",        "Shape",     "Global", kUnitEnum,    0, 2, 0, true,  false, 3},

        // Output stage switchable hard limiter
        {"Output Hard Limit",   "Hard Limit","Global", kUnitGeneric, 0, 1, 0, true,  false, 2},
    };
    return infos[id];
}

inline double plainToNormalized(ParamID id, double plain) {
    const auto& info = paramInfo(id);
    plain = std::clamp(plain, info.minPlain, info.maxPlain);
    if (info.isLog && info.minPlain > 0.0) {
        return std::log(plain / info.minPlain) / std::log(info.maxPlain / info.minPlain);
    }
    return (plain - info.minPlain) / (info.maxPlain - info.minPlain);
}

inline double normalizedToPlain(ParamID id, double norm) {
    const auto& info = paramInfo(id);
    norm = std::clamp(norm, 0.0, 1.0);
    if (info.isDiscrete && info.numSteps > 1) {
        int step = static_cast<int>(std::lround(norm * (info.numSteps - 1)));
        return info.minPlain + step * (info.maxPlain - info.minPlain) / (info.numSteps - 1);
    }
    if (info.isLog && info.minPlain > 0.0) {
        return info.minPlain * std::pow(info.maxPlain / info.minPlain, norm);
    }
    return info.minPlain + norm * (info.maxPlain - info.minPlain);
}

inline std::string formatParamValue(ParamID id, double plain) {
    const auto& info = paramInfo(id);
    switch (info.unit) {
        case kUnitPercent:
            return std::to_string(static_cast<int>(std::lround(plain * 100.0))) + " %";
        case kUnitDegrees:
            return std::to_string(static_cast<int>(std::lround(plain))) + " deg";
        case kUnitSemitones:
            return (plain > 0 ? "+" : "") + std::to_string(static_cast<int>(std::lround(plain))) + " st";
        case kUnitCents:
            return (plain > 0 ? "+" : "") + std::to_string(static_cast<int>(std::lround(plain))) + " ct";
        case kUnitMilliseconds:
            return std::to_string(static_cast<int>(std::lround(plain))) + " ms";
        case kUnitHertz:
            if (plain >= 1000.0) {
                char buf[32];
                std::snprintf(buf, sizeof(buf), "%.2f kHz", plain / 1000.0);
                return buf;
            }
            {
                char buf[32];
                std::snprintf(buf, sizeof(buf), "%.1f Hz", plain);
                return buf;
            }
        case kUnitOctaves:
            {
                char buf[32];
                std::snprintf(buf, sizeof(buf), "%+.2f oct", plain);
                return buf;
            }
        case kUnitEnum: {
            if (id == pFilterType) {
                static const char* names[] = {"Low Pass", "High Pass", "Band Pass"};
                return names[std::clamp(static_cast<int>(std::lround(plain)), 0, 2)];
            }
            if (id == pLfo1Shape || id == pLfo2Shape) {
                static const char* names[] = {"Sine", "Triangle", "Saw", "Square"};
                return names[std::clamp(static_cast<int>(std::lround(plain)), 0, 3)];
            }
            if (id == pOutputShape) {
                static const char* names[] = {"Soft", "Hard", "Fold"};
                return names[std::clamp(static_cast<int>(std::lround(plain)), 0, 2)];
            }
            static const char* names[] = {"Sine", "Triangle", "Saw", "Square", "Reverse Saw", "Super Saw", "Custom"};
            return names[std::clamp(static_cast<int>(std::lround(plain)), 0, 6)];
        }
        case kUnitVoices:
            return std::to_string(static_cast<int>(std::lround(plain))) + " voices";
        case kUnitGeneric:
            if (id == pLfo1TempoSync || id == pLfo2TempoSync) {
                return plain > 0.5 ? "Tempo" : "Free";
            }
            if (id == pFilterKeyTrackInvert || id == pOutputLimiter) {
                return plain > 0.5 ? "On" : "Off";
            }
            {
                char buf[32];
                std::snprintf(buf, sizeof(buf), "%.2f", plain);
                return buf;
            }
        default:
            {
                char buf[32];
                std::snprintf(buf, sizeof(buf), "%.2f", plain);
                return buf;
            }
    }
}

struct ParamValues {
    double v[kNumParams];

    ParamValues() {
        for (ParamID id = 0; id < kNumParams; ++id) {
            v[id] = paramInfo(id).defaultPlain;
        }
    }

    double get(ParamID id) const { return v[id]; }
    float getf(ParamID id) const { return static_cast<float>(v[id]); }
    int geti(ParamID id) const { return static_cast<int>(std::lround(v[id])); }
    void setPlain(ParamID id, double plain) { v[id] = std::clamp(plain, paramInfo(id).minPlain, paramInfo(id).maxPlain); }
    void setNormalized(ParamID id, double norm) { v[id] = normalizedToPlain(id, norm); }
    double normalized(ParamID id) const { return plainToNormalized(id, v[id]); }
};

} // namespace yarrrgnome
