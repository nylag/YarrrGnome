#pragma once

#include "parameters.h"
#include "wavetables.h"

#include <array>
#include <cmath>
#include <cstdint>

namespace yarrrgnome {

constexpr int kMaxVoices = 12;
constexpr int kMaxUnison = 4;

struct SynthContext {
    float sampleRate = 48000.f;
    float tempo = 0.f;      // BPM, 0 when host tempo unavailable
};

struct Env {
    enum Stage { kIdle, kAttack, kDecay, kSustain, kRelease };
    Stage stage = kIdle;
    float value = 0.f;

    void start();
    void release();
    float next(float attackSec, float decaySec, float sustain, float releaseSec, float sampleRate);
};

struct SVF {
    float ic1eq = 0.f;
    float ic2eq = 0.f;
    void reset() { ic1eq = ic2eq = 0.f; }
    float process(float input, int type, float cutoffHz, float resonance, float sampleRate);
};

struct Voice {
    bool active = false;
    bool releasing = false;
    int note = 0;
    std::int32_t noteId = -1;
    float velocity = 0.f;
    float tuningSemitones = 0.f;
    float phaseAOffset = 0.f;   // 0..1, snapshot at note-on
    float phaseBOffset = 0.f;
    // Cycle positions (0..period, where period = 1 + blank) for A and B.
    // Positions in [1, period) are the silent gap between complete waves.
    std::array<float, kMaxUnison> oscPhaseA{};
    std::array<float, kMaxUnison> oscPhaseB{};
    float lfo1Phase = 0.f;
    float lfo2Phase = 0.f;
    uint64_t serial = 0;
    Env ampEnv;
    Env filterEnv;
    SVF filterL;
    SVF filterR;
};

class SynthEngine {
public:
    void initialize(float sampleRate);

    void setParameter(ParamID id, double normalized);
    void setAllParameters(const ParamValues& values);
    const ParamValues& currentParameters() const { return smooth_; }

    void noteOn(int note, float velocity, float tuningSemitones = 0.f, std::int32_t noteId = -1);
    void setCustomCycle(int gen, const CustomCycle& cycle) { bank_.setCustomCycle(gen, cycle); }
    void setNoteTuning(std::int32_t noteId, float tuningSemitones);
    void noteOff(int note);
    void allNotesOff();
    void setPitchBend(float semitones) { pitchBend_ = semitones; }
    void setModWheel(float value) { modWheel_ = std::clamp(value, 0.f, 1.f); }

    void render(float* left, float* right, int numSamples, const SynthContext& ctx);
    const WavetableBank& wavetables() const { return bank_; }
    int activeVoiceCount() const;

    // Per-generator output scopes: post-blank, post-amp generator signal
    // (summed across voices, pre-balance/filter/master), downsampled for the
    // editor. Frames are drained by the processor after each render segment.
    static constexpr int kGenScopeStride = 4;
    void resetGenScopes();
    bool takeGenScopeFrame(int gen, float* out);

private:
    void smoothParameters();
    float lfoShape(int shape, float phase) const;
    float evalGenerator(int m1, int m2, float mipBlend, float phase, int startShape,
                        int endShape, float morph, const CustomTables* custom, int gen) const;
    Voice* allocateVoice();

    WavetableBank bank_;
    ParamValues target_;
    ParamValues smooth_;
    std::array<Voice, kMaxVoices> voices_{};
    uint64_t nextSerial_ = 1;
    float pitchBend_ = 0.f;
    float modWheel_ = 0.f;
    float sampleRate_ = 48000.f;

    std::array<std::array<float, kScopeSamples>, 2> genScopeFrame_{};
    std::array<int, 2> genScopeFill_{0, 0};
    std::array<float, 2> genScopeAccum_{0.f, 0.f};
    std::array<bool, 2> genScopeReady_{false, false};
    int genScopeDecim_ = 0;
};

} // namespace yarrrgnome
