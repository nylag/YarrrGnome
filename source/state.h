#pragma once

#include "parameters.h"

#include "pluginterfaces/base/ibstream.h"

#include <array>
#include <cstdint>

namespace yarrrgnome {

constexpr int32_t kStateMagic = 0x5952474E; // 'YRGN'
constexpr int32_t kStateVersion = 2;        // v2 adds the two drawn custom cycles

using NormalizedParams = std::array<double, yarrrgnome::kNumParams>;

inline NormalizedParams defaultNormalizedParams() {
    NormalizedParams out{};
    ParamValues defaults;
    for (ParamID id = 0; id < kNumParams; ++id) {
        out[id] = defaults.normalized(id);
    }
    return out;
}

inline Steinberg::tresult writeParamState(Steinberg::IBStream* stream, const NormalizedParams& params,
                                          const CustomCycle& customA, const CustomCycle& customB) {
    using namespace Steinberg;
    int32_t magic = kStateMagic;
    int32_t version = kStateVersion;
    int32_t count = static_cast<int32_t>(kNumParams);
    if (stream->write(&magic, sizeof(magic)) != kResultTrue) return kResultFalse;
    if (stream->write(&version, sizeof(version)) != kResultTrue) return kResultFalse;
    if (stream->write(&count, sizeof(count)) != kResultTrue) return kResultFalse;
    for (ParamID id = 0; id < kNumParams; ++id) {
        float value = static_cast<float>(params[id]);
        if (stream->write(&value, sizeof(value)) != kResultTrue) return kResultFalse;
    }
    int32_t customSize = static_cast<int32_t>(kCustomCycleSize);
    if (stream->write(&customSize, sizeof(customSize)) != kResultTrue) return kResultFalse;
    for (int i = 0; i < kCustomCycleSize; ++i) {
        float value = customA[i];
        if (stream->write(&value, sizeof(value)) != kResultTrue) return kResultFalse;
    }
    for (int i = 0; i < kCustomCycleSize; ++i) {
        float value = customB[i];
        if (stream->write(&value, sizeof(value)) != kResultTrue) return kResultFalse;
    }
    return kResultTrue;
}

inline Steinberg::tresult readParamState(Steinberg::IBStream* stream, NormalizedParams& params,
                                         CustomCycle& customA, CustomCycle& customB) {
    using namespace Steinberg;
    int32_t magic = 0;
    int32_t version = 0;
    int32_t count = 0;
    if (stream->read(&magic, sizeof(magic)) != kResultTrue || magic != kStateMagic) return kResultFalse;
    if (stream->read(&version, sizeof(version)) != kResultTrue ||
        version < 1 || version > kStateVersion) {
        return kResultFalse;
    }
    if (stream->read(&count, sizeof(count)) != kResultTrue || count < 0 || count > 4096) return kResultFalse;

    params = defaultNormalizedParams();
    customA = defaultCustomCycle();
    customB = defaultCustomCycle();

    int32_t readable = count < static_cast<int32_t>(kNumParams) ? count : static_cast<int32_t>(kNumParams);
    for (int32_t i = 0; i < readable; ++i) {
        float value = 0.f;
        if (stream->read(&value, sizeof(value)) != kResultTrue) return kResultFalse;
        params[i] = std::clamp(static_cast<double>(value), 0.0, 1.0);
    }
    // Older/newer states may contain a different parameter count; consume the
    // remaining values so the stream stays aligned for the custom-wave data.
    for (int32_t i = readable; i < count; ++i) {
        float ignored = 0.f;
        if (stream->read(&ignored, sizeof(ignored)) != kResultTrue) return kResultFalse;
    }

    if (version >= 2) {
        int32_t customSize = 0;
        if (stream->read(&customSize, sizeof(customSize)) != kResultTrue ||
            customSize != static_cast<int32_t>(kCustomCycleSize)) {
            return kResultFalse;
        }
        auto readCycle = [&](CustomCycle& cycle) {
            for (int i = 0; i < kCustomCycleSize; ++i) {
                float value = 0.f;
                if (stream->read(&value, sizeof(value)) != kResultTrue) return false;
                cycle[i] = std::isfinite(value) ? std::clamp(value, -1.f, 1.f) : 0.f;
            }
            return true;
        };
        if (!readCycle(customA) || !readCycle(customB)) return kResultFalse;
    }
    return kResultTrue;
}

} // namespace yarrrgnome
