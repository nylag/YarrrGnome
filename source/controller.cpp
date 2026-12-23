#include "controller.h"
#include "editor.h"
#include "pluginids.h"

#include "pluginterfaces/base/ustring.h"
#include "pluginterfaces/vst/ivstattributes.h"
#include "pluginterfaces/vst/ivstmidicontrollers.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <string>

namespace Steinberg {
namespace Vst {

using namespace yarrrgnome;

namespace {
constexpr UnitID kUnitOscA = 1;
constexpr UnitID kUnitOscB = 2;
constexpr UnitID kUnitOsc = 3;
constexpr UnitID kUnitAmpEnv = 4;
constexpr UnitID kUnitFilter = 5;
constexpr UnitID kUnitLfo1 = 6;
constexpr UnitID kUnitLfo2 = 7;
constexpr UnitID kUnitGlobal = 8;

UnitID groupToUnitId(const char* group) {
    if (strcmp(group, "Generator A") == 0) return kUnitOscA;
    if (strcmp(group, "Generator B") == 0) return kUnitOscB;
    if (strcmp(group, "Oscillator") == 0) return kUnitOsc;
    if (strcmp(group, "Amp Envelope") == 0) return kUnitAmpEnv;
    if (strcmp(group, "Filter") == 0) return kUnitFilter;
    if (strcmp(group, "LFO 1") == 0) return kUnitLfo1;
    if (strcmp(group, "LFO 2") == 0) return kUnitLfo2;
    return kUnitGlobal;
}

const char* unitName(UnitID id) {
    switch (id) {
        case kUnitOscA: return "Generator A";
        case kUnitOscB: return "Generator B";
        case kUnitOsc: return "Oscillator";
        case kUnitAmpEnv: return "Amp Envelope";
        case kUnitFilter: return "Filter";
        case kUnitLfo1: return "LFO 1";
        case kUnitLfo2: return "LFO 2";
        default: return "Global";
    }
}

const char* unitForParam(ParamUnit unit) {
    switch (unit) {
        case kUnitPercent: return "%";
        case kUnitDegrees: return "deg";
        case kUnitSemitones: return "st";
        case kUnitCents: return "ct";
        case kUnitMilliseconds: return "ms";
        case kUnitHertz: return "Hz";
        case kUnitOctaves: return "oct";
        case kUnitVoices: return "voices";
        default: return "";
    }
}
} // namespace

tresult PLUGIN_API YarrrGnomeController::initialize(FUnknown* context) {
    tresult result = EditControllerEx1::initialize(context);
    if (result != kResultTrue) return result;

    UnitInfo root{};
    root.id = kRootUnitId;
    root.parentUnitId = kNoParentUnitId;
    UString(root.name, USTRINGSIZE(root.name)).assign(USTRING("Yarrr Gnome"));
    addUnit(new Unit(root));

    constexpr UnitID unitIds[] = {kUnitOscA, kUnitOscB, kUnitOsc, kUnitAmpEnv,
                                  kUnitFilter, kUnitLfo1, kUnitLfo2, kUnitGlobal};
    for (UnitID uid : unitIds) {
        UnitInfo info{};
        info.id = uid;
        info.parentUnitId = kRootUnitId;
        UString(info.name, USTRINGSIZE(info.name)).assign(USTRING(unitName(uid)));
        addUnit(new Unit(info));
    }

    for (ParamID id = 0; id < kNumParams; ++id) {
        const auto& info = paramInfo(id);
        Parameter* param = new Parameter();
        ParameterInfo& pinfo = param->getInfo();
        UString(pinfo.title, USTRINGSIZE(pinfo.title)).assign(USTRING(info.name));
        UString(pinfo.shortTitle, USTRINGSIZE(pinfo.shortTitle)).assign(USTRING(info.shortName));
        UString(pinfo.units, USTRINGSIZE(pinfo.units)).assign(USTRING(unitForParam(info.unit)));
        pinfo.id = id;
        pinfo.unitId = groupToUnitId(info.group);
        pinfo.flags = ParameterInfo::kCanAutomate;
        pinfo.defaultNormalizedValue = plainToNormalized(id, info.defaultPlain);
        pinfo.stepCount = info.isDiscrete
            ? static_cast<int32>((info.numSteps > 1 ? info.numSteps - 1 : static_cast<int>(info.maxPlain - info.minPlain)))
            : kStepCountContinuous;
        param->setNormalized(pinfo.defaultNormalizedValue);
        parameters.addParameter(param);
    }

    return kResultTrue;
}

tresult PLUGIN_API YarrrGnomeController::terminate() {
    return EditControllerEx1::terminate();
}

NormalizedParams YarrrGnomeController::currentNormalized() {
    NormalizedParams out{};
    for (ParamID id = 0; id < kNumParams; ++id) {
        out[id] = getParamNormalized(id);
    }
    return out;
}

void YarrrGnomeController::storeCustomCycles(const CustomCycle& a, const CustomCycle& b) {
    {
        std::lock_guard<std::mutex> lock(customMutex_);
        customCycles_[0] = a;
        customCycles_[1] = b;
    }
    customRevision_[0].fetch_add(1, std::memory_order_release);
    customRevision_[1].fetch_add(1, std::memory_order_release);
}

CustomCycle YarrrGnomeController::customCycle(int index) const {
    std::lock_guard<std::mutex> lock(customMutex_);
    return customCycles_[std::clamp(index, 0, 1)];
}

uint32_t YarrrGnomeController::customRevision(int index) const {
    return customRevision_[std::clamp(index, 0, 1)].load(std::memory_order_acquire);
}

void YarrrGnomeController::broadcastCustomCycle(int index, const CustomCycle& cycle) {
    IMessage* message = allocateMessage();
    if (!message) return;
    message->setMessageID("CustomWave");
    if (IAttributeList* attrs = message->getAttributes()) {
        attrs->setInt("Index", static_cast<int64>(index));
        attrs->setBinary("Cycle", cycle.data(),
                         static_cast<uint32>(cycle.size() * sizeof(float)));
    }
    sendMessage(message);
    message->release();
}

void YarrrGnomeController::updateCustomCycle(int index, const CustomCycle& cycle) {
    index = std::clamp(index, 0, 1);
    CustomCycle cleaned = cycle;
    for (float& s : cleaned) {
        s = std::isfinite(s) ? std::clamp(s, -1.f, 1.f) : 0.f;
    }
    {
        std::lock_guard<std::mutex> lock(customMutex_);
        customCycles_[index] = cleaned;
    }
    customRevision_[index].fetch_add(1, std::memory_order_release);
    broadcastCustomCycle(index, cleaned);
}

void YarrrGnomeController::resetCustomCycle(int index) {
    updateCustomCycle(index, defaultCustomCycle());
}

tresult PLUGIN_API YarrrGnomeController::setComponentState(IBStream* state) {
    NormalizedParams loaded;
    CustomCycle loadedA;
    CustomCycle loadedB;
    tresult result = readParamState(state, loaded, loadedA, loadedB);
    if (result != kResultTrue) return result;
    for (ParamID id = 0; id < kNumParams; ++id) {
        setParamNormalized(id, loaded[id]);
    }
    storeCustomCycles(loadedA, loadedB);
    return kResultTrue;
}

tresult PLUGIN_API YarrrGnomeController::getState(IBStream* state) {
    CustomCycle a;
    CustomCycle b;
    {
        std::lock_guard<std::mutex> lock(customMutex_);
        a = customCycles_[0];
        b = customCycles_[1];
    }
    return writeParamState(state, currentNormalized(), a, b);
}

tresult PLUGIN_API YarrrGnomeController::setState(IBStream* state) {
    NormalizedParams loaded;
    CustomCycle loadedA;
    CustomCycle loadedB;
    tresult result = readParamState(state, loaded, loadedA, loadedB);
    if (result != kResultTrue) return result;
    for (ParamID id = 0; id < kNumParams; ++id) {
        setParamNormalized(id, loaded[id]);
    }
    storeCustomCycles(loadedA, loadedB);
    return kResultTrue;
}

tresult PLUGIN_API YarrrGnomeController::getParamStringByValue(ParamID tag, ParamValue valueNormalized,
                                                              String128 string) {
    if (tag >= kNumParams) return kInvalidArgument;
    std::string text = formatParamValue(tag, normalizedToPlain(tag, valueNormalized));
    UString(string, 128).fromAscii(text.c_str());
    return kResultTrue;
}

tresult PLUGIN_API YarrrGnomeController::getParamValueByString(ParamID tag, TChar* string,
                                                              ParamValue& valueNormalized) {
    if (tag >= kNumParams) return kInvalidArgument;
    UString wrapper(string, -1);
    char ascii[128] = {};
    wrapper.toAscii(ascii, static_cast<int32>(sizeof(ascii)));
    std::string text(ascii);
    auto trim = [](std::string s) {
        auto isSpace = [](unsigned char c) { return std::isspace(c) != 0; };
        while (!s.empty() && isSpace(static_cast<unsigned char>(s.front()))) s.erase(s.begin());
        while (!s.empty() && isSpace(static_cast<unsigned char>(s.back()))) s.pop_back();
        return s;
    };
    auto iequal = [](const std::string& a, const char* b) {
        std::string lb = b;
        std::transform(lb.begin(), lb.end(), lb.begin(),
                       [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
        return a == lb;
    };

    text = trim(text);
    std::string lower = text;
    std::transform(lower.begin(), lower.end(), lower.begin(),
                   [](unsigned char c) { return static_cast<char>(std::tolower(c)); });

    // Compact form: lowercase with spaces removed ("Reverse Saw" -> "reversesaw").
    std::string compact;
    for (char c : lower) {
        if (c != ' ' && c != '-' && c != '_') compact.push_back(c);
    }

    const auto& info = paramInfo(tag);
    if (info.unit == kUnitEnum) {
        if (tag == pFilterType) {
            static const char* filterNames[] = {"lowpass", "highpass", "bandpass"};
            for (int i = 0; i < 3; ++i) {
                if (compact == filterNames[i]) {
                    valueNormalized = plainToNormalized(tag, static_cast<double>(i));
                    return kResultTrue;
                }
            }
        } else if (tag == pOutputShape) {
            static const char* outputShapeNames[] = {"soft", "hard", "fold"};
            for (int i = 0; i < 3; ++i) {
                if (compact == outputShapeNames[i]) {
                    valueNormalized = plainToNormalized(tag, static_cast<double>(i));
                    return kResultTrue;
                }
            }
        } else {
            static const char* shapeNames[] = {"sine", "triangle", "saw", "square",
                                               "reversesaw", "supersaw", "custom"};
            static const char* shapeAliases[] = {"", "", "", "",
                                                 "revsaw", "stackedsaw", "drawn"};
            const int shapeCount = (tag == pLfo1Shape || tag == pLfo2Shape) ? 4 : 7;
            for (int i = 0; i < shapeCount; ++i) {
                if (compact == shapeNames[i] ||
                    (shapeAliases[i][0] != '\0' && compact == shapeAliases[i])) {
                    valueNormalized = plainToNormalized(tag, static_cast<double>(i));
                    return kResultTrue;
                }
            }
        }
    }
    if (tag == pLfo1TempoSync || tag == pLfo2TempoSync) {
        if (iequal(lower, "Free") || iequal(lower, "Off")) {
            valueNormalized = 0.0;
            return kResultTrue;
        }
        if (iequal(lower, "Tempo") || iequal(lower, "On")) {
            valueNormalized = 1.0;
            return kResultTrue;
        }
    }
    if (tag == pFilterKeyTrackInvert || tag == pOutputLimiter) {
        if (iequal(lower, "Off") || iequal(lower, "Disabled")) {
            valueNormalized = 0.0;
            return kResultTrue;
        }
        if (iequal(lower, "On") || iequal(lower, "Enabled")) {
            valueNormalized = 1.0;
            return kResultTrue;
        }
    }

    char* end = nullptr;
    double value = std::strtod(text.c_str(), &end);
    if (end == text.c_str()) return kResultFalse;
    const std::string suffix = trim(end);
    if (suffix == "kHz" || suffix == "khz") value *= 1000.0;
    if (info.unit == kUnitPercent) value /= 100.0;
    valueNormalized = plainToNormalized(tag, value);
    return kResultTrue;
}

IPlugView* PLUGIN_API YarrrGnomeController::createView(FIDString name) {
    if (name && strcmp(name, ViewType::kEditor) == 0) {
        return new YarrrGnomeEditor(this);
    }
    return nullptr;
}

tresult PLUGIN_API YarrrGnomeController::getMidiControllerAssignment(int32 busIndex, int16 /*channel*/,
                                                                    CtrlNumber midiControllerNumber,
                                                                    ParamID& tag) {
    if (busIndex != 0) return kResultFalse;
    if (midiControllerNumber == kCtrlModWheel) {
        tag = pModWheel;
        return kResultTrue;
    }
    if (midiControllerNumber == kPitchBend) {
        tag = pPitchBend;
        return kResultTrue;
    }
    return kResultFalse;
}

void YarrrGnomeController::pushOutputPeaks(float left, float right) {
    auto update = [](std::atomic<float>& target, float value) {
        float current = target.load(std::memory_order_relaxed);
        while (value > current &&
               !target.compare_exchange_weak(current, value, std::memory_order_relaxed)) {
        }
    };
    update(outputPeakL_, left);
    update(outputPeakR_, right);
}

void YarrrGnomeController::consumeOutputPeaks(float& left, float& right) {
    left = outputPeakL_.exchange(0.f, std::memory_order_relaxed);
    right = outputPeakR_.exchange(0.f, std::memory_order_relaxed);
}

void YarrrGnomeController::pushScopeFrame(const float* samples, int count) {
    if (!samples || count <= 0) return;
    count = std::min(count, static_cast<int>(kScopeSamples));
    constexpr uint32_t mask = static_cast<uint32_t>(kScopeRingSize - 1);
    uint32_t pos = scopeWritePos_.load(std::memory_order_relaxed);
    for (int i = 0; i < count; ++i) {
        scopeRing_[(pos + static_cast<uint32_t>(i)) & mask] = samples[i];
    }
    scopeWritePos_.store(pos + static_cast<uint32_t>(count), std::memory_order_release);
}

void YarrrGnomeController::copyScopeRange(uint32_t endPos, float* out, int count) const {
    if (!out || count <= 0) return;
    count = std::min(count, static_cast<int>(kScopeSamples));
    constexpr uint32_t mask = static_cast<uint32_t>(kScopeRingSize - 1);
    for (int attempt = 0; attempt < 4; ++attempt) {
        const uint32_t start = endPos - static_cast<uint32_t>(count);
        float tmp[kScopeSamples];
        for (int i = 0; i < count; ++i) {
            tmp[i] = scopeRing_[(start + static_cast<uint32_t>(i)) & mask];
        }
        const uint32_t now = scopeWritePos_.load(std::memory_order_acquire);
        if (now - start <= static_cast<uint32_t>(kScopeRingSize)) {
            for (int i = 0; i < count; ++i) out[i] = tmp[i];
            return;
        }
        endPos = now;
    }
    const uint32_t start = endPos - static_cast<uint32_t>(count);
    for (int i = 0; i < count; ++i) out[i] = scopeRing_[(start + static_cast<uint32_t>(i)) & mask];
}

void YarrrGnomeController::pushGenScopeFrame(int gen, const float* samples, int count) {
    if (!samples || count <= 0 || gen < 0 || gen > 1) return;
    count = std::min(count, static_cast<int>(kScopeSamples));
    constexpr uint32_t mask = static_cast<uint32_t>(kScopeRingSize - 1);
    auto& ring = genScopeRing_[gen];
    uint32_t pos = genScopeWritePos_[gen].load(std::memory_order_relaxed);
    for (int i = 0; i < count; ++i) {
        ring[(pos + static_cast<uint32_t>(i)) & mask] = samples[i];
    }
    genScopeWritePos_[gen].store(pos + static_cast<uint32_t>(count), std::memory_order_release);
}

void YarrrGnomeController::copyGenScopeRange(int gen, uint32_t endPos, float* out, int count) const {
    if (!out || count <= 0 || gen < 0 || gen > 1) return;
    count = std::min(count, static_cast<int>(kScopeSamples));
    constexpr uint32_t mask = static_cast<uint32_t>(kScopeRingSize - 1);
    const auto& ring = genScopeRing_[gen];
    for (int attempt = 0; attempt < 4; ++attempt) {
        const uint32_t start = endPos - static_cast<uint32_t>(count);
        float tmp[kScopeSamples];
        for (int i = 0; i < count; ++i) {
            tmp[i] = ring[(start + static_cast<uint32_t>(i)) & mask];
        }
        const uint32_t now = genScopeWritePos_[gen].load(std::memory_order_acquire);
        if (now - start <= static_cast<uint32_t>(kScopeRingSize)) {
            for (int i = 0; i < count; ++i) out[i] = tmp[i];
            return;
        }
        endPos = now;
    }
    const uint32_t start = endPos - static_cast<uint32_t>(count);
    for (int i = 0; i < count; ++i) out[i] = ring[(start + static_cast<uint32_t>(i)) & mask];
}

tresult PLUGIN_API YarrrGnomeController::notify(IMessage* message) {
    if (message && strcmp(message->getMessageID(), "OutputLevel") == 0) {
        double left = 0.0;
        double right = 0.0;
        if (message->getAttributes()) {
            message->getAttributes()->getFloat("L", left);
            message->getAttributes()->getFloat("R", right);
        }
        pushOutputPeaks(static_cast<float>(left), static_cast<float>(right));
        return kResultOk;
    }
    if (message && strcmp(message->getMessageID(), "OutputScope") == 0) {
        if (message->getAttributes()) {
            const void* data = nullptr;
            uint32 size = 0;
            if (message->getAttributes()->getBinary("Samples", data, size) == kResultTrue &&
                data && size >= sizeof(float)) {
                const int count = std::min(static_cast<int>(size / sizeof(float)),
                                           static_cast<int>(kScopeSamples));
                pushScopeFrame(static_cast<const float*>(data), count);
            }
        }
        return kResultOk;
    }
    if (message && strcmp(message->getMessageID(), "GenScope") == 0) {
        if (message->getAttributes()) {
            int64 index = 0;
            const void* data = nullptr;
            uint32 size = 0;
            if (message->getAttributes()->getInt("Index", index) == kResultTrue &&
                message->getAttributes()->getBinary("Samples", data, size) == kResultTrue &&
                data && size >= sizeof(float)) {
                const int count = std::min(static_cast<int>(size / sizeof(float)),
                                           static_cast<int>(kScopeSamples));
                pushGenScopeFrame(static_cast<int>(index), static_cast<const float*>(data), count);
            }
        }
        return kResultOk;
    }
    return EditControllerEx1::notify(message);
}

} // namespace Vst
} // namespace Steinberg
