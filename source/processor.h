#pragma once

#include "parameters.h"
#include "state.h"
#include "synth.h"

#include "public.sdk/source/vst/vstaudioeffect.h"

#include <array>
#include <vector>

namespace Steinberg {
namespace Vst {

class YarrrGnomeProcessor : public AudioEffect {
public:
    static FUnknown* createInstance(void* /*context*/) {
        return (IAudioProcessor*)new YarrrGnomeProcessor();
    }

    YarrrGnomeProcessor();

    tresult PLUGIN_API initialize(FUnknown* context) SMTG_OVERRIDE;
    tresult PLUGIN_API terminate() SMTG_OVERRIDE;
    tresult PLUGIN_API getControllerClassId(TUID classId) SMTG_OVERRIDE;
    tresult PLUGIN_API setBusArrangements(SpeakerArrangement* inputs, int32 numIns,
                                          SpeakerArrangement* outputs, int32 numOuts) SMTG_OVERRIDE;
    tresult PLUGIN_API canProcessSampleSize(int32 symbolicSampleSize) SMTG_OVERRIDE;
    tresult PLUGIN_API setupProcessing(ProcessSetup& setup) SMTG_OVERRIDE;
    tresult PLUGIN_API setProcessing(TBool state) SMTG_OVERRIDE;
    tresult PLUGIN_API process(ProcessData& data) SMTG_OVERRIDE;
    uint32 PLUGIN_API getProcessContextRequirements() SMTG_OVERRIDE;

    tresult PLUGIN_API setState(IBStream* state) SMTG_OVERRIDE;
    tresult PLUGIN_API getState(IBStream* state) SMTG_OVERRIDE;

    // Receives editor edits for the drawable custom cycles from the controller.
    tresult PLUGIN_API notify(IMessage* message) SMTG_OVERRIDE;

    OBJ_METHODS(YarrrGnomeProcessor, AudioEffect)
    DEFINE_INTERFACES
    END_DEFINE_INTERFACES(AudioEffect)
    REFCOUNT_METHODS(AudioEffect)

private:
    struct TimelineEvent {
        int32_t offset = 0;
        enum Kind { kParam, kNoteOn, kNoteOff, kTuning } kind = kParam;
        yarrrgnome::ParamID paramId = 0;
        double norm = 0.0;
        int16 pitch = 0;
        float velocity = 0.f;
        float tuning = 0.f;
        int32 noteId = -1;
    };

    void applyParameter(yarrrgnome::ParamID id, double norm);
    void renderSegment(float* left, float* right, int32 numSamples, ProcessContext* context);
    void sendOutputLevels(float leftPeak, float rightPeak);
    void sendOutputScope();
    void sendGenScope(int gen, const float* samples);
    void applyCustomCycles();

    // Downsampled mono output scope data (post-master, post-shaper) for the editor.
    static constexpr int kScopeStride = 4;
    yarrrgnome::SynthEngine engine_;
    yarrrgnome::NormalizedParams params_;
    yarrrgnome::CustomCycle customA_ = yarrrgnome::defaultCustomCycle();
    yarrrgnome::CustomCycle customB_ = yarrrgnome::defaultCustomCycle();
    std::vector<TimelineEvent> timeline_;
    std::vector<float> tempL_;
    std::vector<float> tempR_;
    std::array<float, yarrrgnome::kScopeSamples> scopeFrame_{};
    std::array<float, yarrrgnome::kScopeSamples> genScopeTmp_{};
    int scopeFill_ = 0;
    int scopeDecim_ = 0;
    float scopeAccum_ = 0.f;
};

} // namespace Vst
} // namespace Steinberg
