#pragma once

#include "parameters.h"
#include "state.h"

#include "public.sdk/source/vst/vsteditcontroller.h"

#include <array>
#include <atomic>
#include <cstdint>
#include <mutex>

namespace Steinberg {
namespace Vst {

class YarrrGnomeController : public EditControllerEx1, public IMidiMapping {
public:
    static FUnknown* createInstance(void* /*context*/) {
        return (IEditController*)new YarrrGnomeController();
    }

    tresult PLUGIN_API initialize(FUnknown* context) SMTG_OVERRIDE;
    tresult PLUGIN_API terminate() SMTG_OVERRIDE;

    tresult PLUGIN_API setComponentState(IBStream* state) SMTG_OVERRIDE;
    tresult PLUGIN_API setState(IBStream* state) SMTG_OVERRIDE;
    tresult PLUGIN_API getState(IBStream* state) SMTG_OVERRIDE;

    tresult PLUGIN_API getParamStringByValue(ParamID tag, ParamValue valueNormalized,
                                             String128 string) SMTG_OVERRIDE;
    tresult PLUGIN_API getParamValueByString(ParamID tag, TChar* string,
                                             ParamValue& valueNormalized) SMTG_OVERRIDE;

    IPlugView* PLUGIN_API createView(FIDString name) SMTG_OVERRIDE;

    tresult PLUGIN_API getMidiControllerAssignment(int32 busIndex, int16 channel,
                                                   CtrlNumber midiControllerNumber,
                                                   ParamID& tag) SMTG_OVERRIDE;

    tresult PLUGIN_API notify(IMessage* message) SMTG_OVERRIDE;

    // Output meter: processor pushes per-block peaks, editor consumes the max
    // since the last poll.
    void pushOutputPeaks(float left, float right);
    void consumeOutputPeaks(float& left, float& right);

    // Output oscilloscope: processor pushes downsampled post-shaper frames
    // into a lock-free SPSC ring; the editor copies the newest window.
    static constexpr int kScopeRingSize = 4096; // power of two
    void pushScopeFrame(const float* samples, int count);
    uint32_t scopeWritePos() const { return scopeWritePos_.load(std::memory_order_acquire); }
    void copyScopeRange(uint32_t endPos, float* out, int count) const;

    // Per-generator output scopes (0 = Yard 1, 1 = Yard 2), same ring scheme
    // as the master output scope.
    void pushGenScopeFrame(int gen, const float* samples, int count);
    uint32_t genScopeWritePos(int gen) const {
        return genScopeWritePos_[std::clamp(gen, 0, 1)].load(std::memory_order_acquire);
    }
    void copyGenScopeRange(int gen, uint32_t endPos, float* out, int count) const;

    // Drawable custom waveforms: index 0 = Generator A, 1 = Generator B.
    // The controller owns the source cycle for the editor and state; editing
    // commits the cycle and broadcasts it to the processor via "CustomWave".
    yarrrgnome::CustomCycle customCycle(int index) const;
    uint32_t customRevision(int index) const;
    void updateCustomCycle(int index, const yarrrgnome::CustomCycle& cycle);
    void resetCustomCycle(int index);

    OBJ_METHODS(YarrrGnomeController, EditControllerEx1)
    DEFINE_INTERFACES
        DEF_INTERFACE(IMidiMapping)
    END_DEFINE_INTERFACES(EditControllerEx1)
    DELEGATE_REFCOUNT(EditControllerEx1)

private:
    yarrrgnome::NormalizedParams currentNormalized();
    void storeCustomCycles(const yarrrgnome::CustomCycle& a, const yarrrgnome::CustomCycle& b);
    void broadcastCustomCycle(int index, const yarrrgnome::CustomCycle& cycle);
    std::atomic<float> outputPeakL_{0.f};
    std::atomic<float> outputPeakR_{0.f};
    std::array<float, kScopeRingSize> scopeRing_{};
    std::atomic<uint32_t> scopeWritePos_{0};
    std::array<std::array<float, kScopeRingSize>, 2> genScopeRing_{};
    std::atomic<uint32_t> genScopeWritePos_[2] = {{0}, {0}};
    mutable std::mutex customMutex_;
    yarrrgnome::CustomCycle customCycles_[2] = {yarrrgnome::defaultCustomCycle(),
                                                yarrrgnome::defaultCustomCycle()};
    std::atomic<uint32_t> customRevision_[2] = {{0}, {0}};
};

} // namespace Vst
} // namespace Steinberg
