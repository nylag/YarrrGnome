#include "synth.h"

#include <algorithm>

namespace yarrrgnome {

namespace {
constexpr float kPi = 3.14159265358979323846f;

inline float msToSec(float ms) { return std::max(0.f, ms) * 0.001f; }

inline float noteToFreq(float midiNote) {
    return 440.f * std::pow(2.f, (midiNote - 69.f) / 12.f);
}

inline float wrapPhase(float p) {
    return p - std::floor(p);
}

inline float wrapPeriod(float p, float period) {
    if (period <= 1.f) return wrapPhase(p);
    return p - std::floor(p / period) * period;
}

// End-of-chain output wave shaper. `clean` is the existing soft-knee guarded
// signal; Drive crossfades from that exact clean signal (0%) into the shaped
// signal (100%). Keep in sync with the shaper notes in README.md.
inline float outputShapeSample(float clean, float drive, int mode) {
    if (drive <= 0.0001f) return clean;
    const float gain = 1.f + 9.f * drive;
    float driven;
    switch (mode) {
        case kOutHard:
            driven = std::clamp(gain * clean, -1.f, 1.f);
            break;
        case kOutFold:
            driven = std::sin(gain * clean * (kPi * 0.5f));
            break;
        case kOutSoft:
        default: {
            const float norm = std::max(1e-4f, std::tanh(gain));
            driven = std::tanh(gain * clean) / norm;
            break;
        }
    }
    return (1.f - drive) * clean + drive * driven;
}
} // namespace

void Env::start() {
    stage = kAttack;
    value = 0.f;
}

void Env::release() {
    if (stage == kIdle) return;
    stage = kRelease;
}

float Env::next(float attackSec, float decaySec, float sustain, float releaseSec, float sampleRate) {
    if (stage == kIdle) return 0.f;
    const float sr = std::max(1.f, sampleRate);
    switch (stage) {
        case kAttack: {
            if (attackSec <= 0.0001f) {
                value = 1.f;
                stage = kDecay;
                break;
            }
            value += 1.f / (attackSec * sr);
            if (value >= 1.f) {
                value = 1.f;
                stage = kDecay;
            }
            break;
        }
        case kDecay: {
            if (decaySec <= 0.0001f) {
                value = sustain;
                stage = kSustain;
                break;
            }
            float coef = sustain > 0.0001f
                ? std::exp(std::log(std::max(0.0001f, sustain)) / (decaySec * sr))
                : std::exp(-7.f / (decaySec * sr));
            value = sustain + (value - sustain) * coef;
            if (std::abs(value - sustain) < 0.0002f) {
                value = sustain;
                stage = kSustain;
            }
            break;
        }
        case kSustain:
            value = sustain;
            break;
        case kRelease: {
            if (releaseSec <= 0.0001f) {
                value = 0.f;
                stage = kIdle;
                break;
            }
            value *= std::exp(-6.9f / (releaseSec * sr));
            if (value < 0.0005f) {
                value = 0.f;
                stage = kIdle;
            }
            break;
        }
        case kIdle:
            break;
    }
    return value;
}

float SVF::process(float input, int type, float cutoffHz, float resonance, float sampleRate) {
    const float fc = std::clamp(cutoffHz, 20.f, 0.45f * sampleRate);
    const float g = std::tan(kPi * fc / sampleRate);
    const float k = 1.f / std::clamp(resonance, 0.5f, 20.f);
    const float a1 = 1.f / (1.f + g * (g + k));
    const float a2 = g * a1;
    const float a3 = g * a2;

    const float v0 = input - ic2eq;
    const float v1 = a1 * ic1eq + a2 * v0;
    const float v2 = ic2eq + a2 * ic1eq + a3 * v0;
    ic1eq = 2.f * v1 - ic1eq;
    ic2eq = 2.f * v2 - ic2eq;

    switch (type) {
        case kHighPass: return input - k * v1 - v2;
        case kBandPass: return v1;
        case kLowPass:
        default:        return v2;
    }
}

void SynthEngine::initialize(float sampleRate) {
    sampleRate_ = std::clamp(sampleRate, 8000.f, 384000.f);
    bank_.initialize(sampleRate_);
    smooth_ = target_;
    allNotesOff();
    resetGenScopes();
}

void SynthEngine::resetGenScopes() {
    genScopeFill_ = {0, 0};
    genScopeAccum_ = {0.f, 0.f};
    genScopeReady_ = {false, false};
    genScopeDecim_ = 0;
}

bool SynthEngine::takeGenScopeFrame(int gen, float* out) {
    if (gen < 0 || gen > 1 || !genScopeReady_[gen] || !out) return false;
    for (int i = 0; i < kScopeSamples; ++i) out[i] = genScopeFrame_[gen][i];
    genScopeReady_[gen] = false;
    genScopeFill_[gen] = 0;
    return true;
}

void SynthEngine::setParameter(ParamID id, double normalized) {
    const auto& info = paramInfo(id);
    double plain = normalizedToPlain(id, normalized);
    target_.v[id] = std::clamp(plain, info.minPlain, info.maxPlain);
    if (info.isDiscrete) {
        smooth_.v[id] = target_.v[id];
    }
}

void SynthEngine::setAllParameters(const ParamValues& values) {
    target_ = values;
    smooth_ = values;
}

Voice* SynthEngine::allocateVoice() {
    Voice* oldestRelease = nullptr;
    Voice* oldestActive = nullptr;
    for (auto& v : voices_) {
        if (!v.active) return &v;
        if (v.releasing && (!oldestRelease || v.serial < oldestRelease->serial)) oldestRelease = &v;
        if (!oldestActive || v.serial < oldestActive->serial) oldestActive = &v;
    }
    Voice* chosen = oldestRelease ? oldestRelease : oldestActive;
    if (chosen) {
        chosen->active = false;
        chosen->releasing = false;
    }
    return chosen;
}

void SynthEngine::noteOn(int note, float velocity, float tuningSemitones, std::int32_t noteId) {
    if (!bank_.isReady()) return;
    Voice* v = allocateVoice();
    if (!v) return;

    v->active = true;
    v->releasing = false;
    v->note = note;
    v->noteId = noteId;
    v->velocity = std::clamp(velocity, 0.f, 1.f);
    v->tuningSemitones = tuningSemitones;
    v->serial = nextSerial_++;
    v->phaseAOffset = wrapPhase(static_cast<float>(smooth_.get(pAPhase)) / 360.f);
    v->phaseBOffset = wrapPhase(static_cast<float>(smooth_.get(pBPhase)) / 360.f);
    v->oscPhaseA.fill(0.f);
    v->oscPhaseB.fill(0.f);
    v->lfo1Phase = 0.f;
    v->lfo2Phase = 0.f;
    v->filterL.reset();
    v->filterR.reset();
    v->ampEnv.start();
    v->filterEnv.start();
}

void SynthEngine::setNoteTuning(std::int32_t noteId, float tuningSemitones) {
    if (noteId < 0) return;
    for (auto& v : voices_) {
        if (v.active && v.noteId == noteId) {
            v.tuningSemitones = tuningSemitones;
        }
    }
}

void SynthEngine::noteOff(int note) {
    for (auto& v : voices_) {
        if (v.active && !v.releasing && v.note == note) {
            v.releasing = true;
            v.ampEnv.release();
            v.filterEnv.release();
        }
    }
}

void SynthEngine::allNotesOff() {
    for (auto& v : voices_) {
        v.active = false;
        v.releasing = false;
        v.ampEnv.stage = Env::kIdle;
        v.ampEnv.value = 0.f;
        v.filterEnv.stage = Env::kIdle;
        v.filterEnv.value = 0.f;
        v.filterL.reset();
        v.filterR.reset();
    }
}

int SynthEngine::activeVoiceCount() const {
    int count = 0;
    for (const auto& v : voices_) if (v.active) ++count;
    return count;
}

void SynthEngine::smoothParameters() {
    const float sr = std::max(1.f, sampleRate_);
    const float coef = 1.f - std::exp(-1.f / (0.008f * sr)); // ~8 ms smoothing
    for (ParamID id = 0; id < kNumParams; ++id) {
        if (!paramInfo(id).isDiscrete) {
            smooth_.v[id] += (target_.v[id] - smooth_.v[id]) * coef;
        }
    }
}

float SynthEngine::lfoShape(int shape, float phase) const {
    phase = wrapPhase(phase);
    switch (shape) {
        case kTriangle:
            if (phase < 0.25f) return 4.f * phase;
            if (phase < 0.75f) return 2.f - 4.f * phase;
            return 4.f * phase - 4.f;
        case kSaw:
            return 2.f * phase - 1.f;
        case kSquare:
            return phase < 0.5f ? 1.f : -1.f;
        case kSine:
        default:
            return std::sin(2.f * kPi * phase);
    }
}

float SynthEngine::evalGenerator(int m1, int m2, float mipBlend, float phase, int startShape,
                                 int endShape, float morph, const CustomTables* custom, int gen) const {
    const float pa = wrapPhase(phase);
    auto at = [&](int mip) {
        const float s0 = bank_.shapeValue(custom, gen, startShape, mip, pa);
        const float s1 = bank_.shapeValue(custom, gen, endShape, mip, pa);
        return s0 + (s1 - s0) * morph;
    };
    float val = at(m1);
    if (m2 != m1 && mipBlend > 0.f) {
        val += (at(m2) - val) * mipBlend;
    }
    return val;
}

void SynthEngine::render(float* left, float* right, int numSamples, const SynthContext& ctx) {
    if (!bank_.isReady() || numSamples <= 0) return;
    if (std::abs(ctx.sampleRate - sampleRate_) > 1.f) {
        initialize(ctx.sampleRate);
    }
    const float sr = sampleRate_;
    const float sendScale = 1.f + modWheel_;

    const int aStart = smooth_.geti(pAStartShape);
    const int aEnd = smooth_.geti(pAEndShape);
    const int bStart = smooth_.geti(pBStartShape);
    const int bEnd = smooth_.geti(pBEndShape);
    const int unison = std::clamp(smooth_.geti(pUnison), 1, kMaxUnison);
    const int filterType = smooth_.geti(pFilterType);
    const int lfo1Shape = smooth_.geti(pLfo1Shape);
    const int lfo2Shape = smooth_.geti(pLfo2Shape);
    const int outputShape = smooth_.geti(pOutputShape);
    const int outputLimiter = smooth_.geti(pOutputLimiter);
    // Immutable snapshot of the two drawn custom cycles for the whole block.
    const std::shared_ptr<const CustomTables> customTables = bank_.acquireCustomTables();
    const CustomTables* custom = customTables.get();

    const float ampAttack = msToSec(smooth_.getf(pAmpAttack));
    const float ampDecay = msToSec(smooth_.getf(pAmpDecay));
    const float ampSustain = smooth_.getf(pAmpSustain);
    const float ampRelease = msToSec(smooth_.getf(pAmpRelease));

    const float filterAttack = msToSec(smooth_.getf(pFilterAttack));
    const float filterDecay = msToSec(smooth_.getf(pFilterDecay));
    const float filterSustain = smooth_.getf(pFilterSustain);
    const float filterRelease = msToSec(smooth_.getf(pFilterRelease));

    const float baseCutoff = smooth_.getf(pFilterCutoff);
    const float resonance = smooth_.getf(pFilterResonance);
    const float filterEnvAmount = smooth_.getf(pFilterEnvAmount);
    const float keyTrack = (smooth_.geti(pFilterKeyTrackInvert) != 0 ? -1.f : 1.f) *
                           smooth_.getf(pFilterKeyTrack);
    const float blankA = std::clamp(smooth_.getf(pABlank), 0.f, 1.f);
    const float blankB = std::clamp(smooth_.getf(pBBlank), 0.f, 1.f);
    const float periodA = 1.f + blankA;
    const float periodB = 1.f + blankB;
    const float unisonDetune = smooth_.getf(pUnisonDetune);
    const float coarse = smooth_.getf(pCoarse);
    const float fine = smooth_.getf(pFine);
    const float velToAmp = smooth_.getf(pVelToAmp);
    const float velToCutoff = smooth_.getf(pVelToCutoff);
    const float master = smooth_.getf(pMasterVolume);

    const float lfo1BaseRate = smooth_.getf(pLfo1Rate);
    const float lfo2BaseRate = smooth_.getf(pLfo2Rate);
    const int lfo1Sync = smooth_.geti(pLfo1TempoSync);
    const int lfo2Sync = smooth_.geti(pLfo2TempoSync);
    const float beatsPerSec = ctx.tempo > 0.f ? ctx.tempo / 60.f : 2.f;
    const float lfo1Rate = lfo1Sync ? lfo1BaseRate * beatsPerSec : lfo1BaseRate;
    const float lfo2Rate = lfo2Sync ? lfo2BaseRate * beatsPerSec : lfo2BaseRate;

    for (int s = 0; s < numSamples; ++s) {
        smoothParameters();

        float mixL = 0.f;
        float mixR = 0.f;
        float genOutA = 0.f;
        float genOutB = 0.f;

        for (auto& v : voices_) {
            if (!v.active) continue;

            float ampEnvVal = v.ampEnv.next(ampAttack, ampDecay, ampSustain, ampRelease, sr);
            float filtEnvVal = v.filterEnv.next(filterAttack, filterDecay, filterSustain, filterRelease, sr);

            if (v.ampEnv.stage == Env::kIdle) {
                v.active = false;
                continue;
            }

            v.lfo1Phase = wrapPhase(v.lfo1Phase + lfo1Rate / sr);
            v.lfo2Phase = wrapPhase(v.lfo2Phase + lfo2Rate / sr);
            const float lfo1 = lfoShape(lfo1Shape, v.lfo1Phase);
            const float lfo2 = lfoShape(lfo2Shape, v.lfo2Phase);

            const float morphA = std::clamp(
                smooth_.getf(pAMorph) +
                sendScale * (lfo1 * smooth_.getf(pLfo1ToMorphA) + lfo2 * smooth_.getf(pLfo2ToMorphA)),
                0.f, 1.f);
            const float morphB = std::clamp(
                smooth_.getf(pBMorph) +
                sendScale * (lfo1 * smooth_.getf(pLfo1ToMorphB) + lfo2 * smooth_.getf(pLfo2ToMorphB)),
                0.f, 1.f);
            const float balance = std::clamp(
                smooth_.getf(pBalance) +
                sendScale * (lfo1 * smooth_.getf(pLfo1ToBalance) + lfo2 * smooth_.getf(pLfo2ToBalance)),
                0.f, 1.f);

            const float lfoPitchCents = sendScale *
                (lfo1 * smooth_.getf(pLfo1ToPitch) + lfo2 * smooth_.getf(pLfo2ToPitch));
            const float lfoCutoffOct = sendScale *
                (lfo1 * smooth_.getf(pLfo1ToCutoff) + lfo2 * smooth_.getf(pLfo2ToCutoff));
            const float lfoAmpDepth = std::clamp(sendScale *
                (std::max(0.f, lfo1) * smooth_.getf(pLfo1ToAmp) +
                 std::max(0.f, lfo2) * smooth_.getf(pLfo2ToAmp)), 0.f, 1.f);

            const float pitchOct = (v.note - 69.f + pitchBend_ + coarse + v.tuningSemitones) / 12.f +
                                   (fine + lfoPitchCents) / 1200.f;
            const float baseFreq = std::clamp(440.f * std::pow(2.f, pitchOct), 10.f, sr * 0.45f);

            int m1 = 0, m2 = 0;
            float mipBlend = 0.f;
            bank_.mipForFrequency(baseFreq, m1, m2, mipBlend);

            float oscL = 0.f;
            float oscR = 0.f;
            float genVoiceA = 0.f;
            float genVoiceB = 0.f;
            for (int u = 0; u < unison; ++u) {
                const float pan = unison > 1 ? (2.f * static_cast<float>(u) / static_cast<float>(unison - 1) - 1.f) * 0.7f : 0.f;
                const float panL = std::sqrt(std::max(0.f, 1.f - std::max(0.f, pan)));
                const float panR = std::sqrt(std::max(0.f, 1.f + std::min(0.f, pan)));

                const float detuneCents = unison > 1
                    ? (2.f * static_cast<float>(u) / static_cast<float>(unison - 1) - 1.f) * unisonDetune
                    : 0.f;
                const float subFreq = baseFreq * std::pow(2.f, detuneCents / 1200.f);
                const float step = subFreq / sr;

                // Each generator runs its own cycle clock: one full waveform
                // cycle [0, 1) followed by a silent gap [1, 1 + blank).
                const float posA = v.oscPhaseA[u];
                const float posB = v.oscPhaseB[u];
                const bool activeA = posA < 1.f;
                const bool activeB = posB < 1.f;
                v.oscPhaseA[u] = wrapPeriod(posA + step, periodA);
                v.oscPhaseB[u] = wrapPeriod(posB + step, periodB);

                const float a = activeA
                    ? evalGenerator(m1, m2, mipBlend, posA + v.phaseAOffset, aStart, aEnd, morphA, custom, 0)
                    : 0.f;
                const float b = activeB
                    ? evalGenerator(m1, m2, mipBlend, posB + v.phaseBOffset, bStart, bEnd, morphB, custom, 1)
                    : 0.f;
                const float val = balance * a + (1.f - balance) * b;
                oscL += val * panL;
                oscR += val * panR;
                genVoiceA += a;
                genVoiceB += b;
            }
            const float invUnison = 1.f / static_cast<float>(unison);
            oscL *= invUnison;
            oscR *= invUnison;
            genVoiceA *= invUnison;
            genVoiceB *= invUnison;

            const float velocityOct = (v.velocity - 0.5f) * 2.f * velToCutoff;
            const float cutoffHz = baseCutoff * std::pow(2.f,
                keyTrack * (v.note - 60.f) / 12.f +
                filtEnvVal * filterEnvAmount +
                lfoCutoffOct + velocityOct);
            const float cutoff = std::clamp(cutoffHz, 20.f, 0.45f * sr);

            const float filtL = v.filterL.process(oscL, filterType, cutoff, resonance, sr);
            const float filtR = v.filterR.process(oscR, filterType, cutoff, resonance, sr);

            const float velGain = std::pow(v.velocity, 0.5f + 1.5f * velToAmp);
            const float amp = ampEnvVal * (1.f - lfoAmpDepth) * velGain;

            mixL += filtL * amp;
            mixR += filtR * amp;
            genOutA += genVoiceA * amp;
            genOutB += genVoiceB * amp;
        }

        // Per-generator output scopes: accumulate the post-blank, post-amp
        // generator signals (pre-balance, pre-filter, pre-master).
        genScopeAccum_[0] += genOutA;
        genScopeAccum_[1] += genOutB;
        if (++genScopeDecim_ >= kGenScopeStride) {
            const float invStride = 1.f / static_cast<float>(kGenScopeStride);
            for (int gen = 0; gen < 2; ++gen) {
                if (!genScopeReady_[gen]) {
                    genScopeFrame_[gen][genScopeFill_[gen]++] = genScopeAccum_[gen] * invStride;
                    if (genScopeFill_[gen] >= kScopeSamples) {
                        genScopeFill_[gen] = 0;
                        genScopeReady_[gen] = true;
                    }
                }
                genScopeAccum_[gen] = 0.f;
            }
            genScopeDecim_ = 0;
        }

        // Transparent below unity; gentle soft knee above 1.0 guards against many-voice peaks.
        auto softClip = [](float x) {
            float ax = std::abs(x);
            if (ax <= 1.0f) return x;
            float excess = ax - 1.0f;
            float shaped = 1.0f + 0.2f * (1.f - std::exp(-excess / 0.2f));
            return x >= 0.f ? shaped : -shaped;
        };

        const float outputDrive = std::clamp(smooth_.getf(pOutputDrive), 0.f, 1.f);
        float outL = outputShapeSample(softClip(mixL * master), outputDrive, outputShape);
        float outR = outputShapeSample(softClip(mixR * master), outputDrive, outputShape);
        // Switchable hard limiter: final brickwall ceiling at full scale.
        if (outputLimiter != 0) {
            outL = std::clamp(outL, -1.f, 1.f);
            outR = std::clamp(outR, -1.f, 1.f);
        }
        left[s] = outL;
        right[s] = outR;
    }
}

} // namespace yarrrgnome
