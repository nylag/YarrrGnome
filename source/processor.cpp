#include "processor.h"
#include "pluginids.h"

#include "pluginterfaces/vst/ivstattributes.h"
#include "pluginterfaces/vst/ivstmessage.h"
#include "pluginterfaces/vst/ivstnoteexpression.h"
#include "pluginterfaces/vst/ivstevents.h"
#include "pluginterfaces/vst/ivstparameterchanges.h"

#include <algorithm>
#include <cmath>
#include <cstring>

namespace Steinberg {
namespace Vst {

using namespace yarrrgnome;

YarrrGnomeProcessor::YarrrGnomeProcessor()
: params_(defaultNormalizedParams()) {
    timeline_.reserve(128);
}

tresult PLUGIN_API YarrrGnomeProcessor::initialize(FUnknown* context) {
    tresult result = AudioEffect::initialize(context);
    if (result != kResultTrue) return result;

    addAudioOutput(STR16("Audio Output"), SpeakerArr::kStereo);
    addEventInput(STR16("Event Input"), 1);
    return kResultTrue;
}

tresult PLUGIN_API YarrrGnomeProcessor::terminate() {
    engine_.allNotesOff();
    return AudioEffect::terminate();
}

tresult PLUGIN_API YarrrGnomeProcessor::getControllerClassId(TUID classId) {
    YarrrGnomeControllerUID.toTUID(classId);
    return kResultTrue;
}

tresult PLUGIN_API YarrrGnomeProcessor::setBusArrangements(SpeakerArrangement* inputs, int32 numIns,
                                                          SpeakerArrangement* outputs, int32 numOuts) {
    if (numIns == 0 && numOuts == 1 && outputs[0] == SpeakerArr::kStereo) {
        return AudioEffect::setBusArrangements(inputs, numIns, outputs, numOuts);
    }
    return kResultFalse;
}

tresult PLUGIN_API YarrrGnomeProcessor::canProcessSampleSize(int32 symbolicSampleSize) {
    return (symbolicSampleSize == kSample32 || symbolicSampleSize == kSample64) ? kResultTrue : kResultFalse;
}

tresult PLUGIN_API YarrrGnomeProcessor::setupProcessing(ProcessSetup& setup) {
    tresult result = AudioEffect::setupProcessing(setup);
    if (result != kResultTrue) return result;
    engine_.initialize(static_cast<float>(setup.sampleRate));
    for (ParamID id = 0; id < kNumParams; ++id) {
        engine_.setParameter(id, params_[id]);
    }
    return kResultTrue;
}

tresult PLUGIN_API YarrrGnomeProcessor::setProcessing(TBool state) {
    engine_.resetGenScopes();
    if (!state) {
        engine_.allNotesOff();
        scopeFill_ = 0;
        scopeDecim_ = 0;
        scopeAccum_ = 0.f;
    }
    return AudioEffect::setProcessing(state);
}

uint32 PLUGIN_API YarrrGnomeProcessor::getProcessContextRequirements() {
    return IProcessContextRequirements::kNeedTempo;
}

void YarrrGnomeProcessor::applyParameter(ParamID id, double norm) {
    if (id >= kNumParams) return;
    params_[id] = std::clamp(norm, 0.0, 1.0);
    engine_.setParameter(id, params_[id]);
    if (id == pModWheel) {
        engine_.setModWheel(static_cast<float>(normalizedToPlain(id, params_[id])));
    } else if (id == pPitchBend) {
        engine_.setPitchBend((params_[id] - 0.5) * 4.0f); // +/- 2 semitones
    }
}

void YarrrGnomeProcessor::applyCustomCycles() {
    engine_.setCustomCycle(0, customA_);
    engine_.setCustomCycle(1, customB_);
}

tresult PLUGIN_API YarrrGnomeProcessor::setState(IBStream* state) {
    NormalizedParams loaded;
    CustomCycle loadedA;
    CustomCycle loadedB;
    tresult result = readParamState(state, loaded, loadedA, loadedB);
    if (result != kResultTrue) return result;
    params_ = loaded;
    customA_ = loadedA;
    customB_ = loadedB;
    for (ParamID id = 0; id < kNumParams; ++id) {
        engine_.setParameter(id, params_[id]);
    }
    engine_.setModWheel(static_cast<float>(normalizedToPlain(pModWheel, params_[pModWheel])));
    engine_.setPitchBend((params_[pPitchBend] - 0.5) * 4.0f);
    applyCustomCycles();
    return kResultTrue;
}

tresult PLUGIN_API YarrrGnomeProcessor::getState(IBStream* state) {
    return writeParamState(state, params_, customA_, customB_);
}

tresult PLUGIN_API YarrrGnomeProcessor::notify(IMessage* message) {
    if (message && strcmp(message->getMessageID(), "CustomWave") == 0) {
        IAttributeList* attrs = message->getAttributes();
        int64 index = -1;
        const void* data = nullptr;
        uint32 size = 0;
        if (!attrs || attrs->getInt("Index", index) != kResultTrue ||
            attrs->getBinary("Cycle", data, size) != kResultTrue || !data ||
            size < sizeof(float) * kCustomCycleSize || (index != 0 && index != 1)) {
            return kResultFalse;
        }
        CustomCycle cycle{};
        std::memcpy(cycle.data(), data, sizeof(float) * kCustomCycleSize);
        for (float& s : cycle) {
            s = std::isfinite(s) ? std::clamp(s, -1.f, 1.f) : 0.f;
        }
        if (index == 0) customA_ = cycle;
        else customB_ = cycle;
        engine_.setCustomCycle(static_cast<int>(index), cycle);
        return kResultOk;
    }
    return AudioEffect::notify(message);
}

void YarrrGnomeProcessor::renderSegment(float* left, float* right, int32 numSamples, ProcessContext* context) {
    if (numSamples <= 0) return;
    SynthContext synthCtx;
    synthCtx.sampleRate = static_cast<float>(processSetup.sampleRate);
    if (context && context->tempo > 0.0) {
        synthCtx.tempo = static_cast<float>(context->tempo);
    }
    engine_.render(left, right, numSamples, synthCtx);
    for (int gen = 0; gen < 2; ++gen) {
        while (engine_.takeGenScopeFrame(gen, genScopeTmp_.data())) {
            sendGenScope(gen, genScopeTmp_.data());
        }
    }
}

tresult PLUGIN_API YarrrGnomeProcessor::process(ProcessData& data) {
    const int32 numSamples = data.numSamples;
    const bool hadVoices = engine_.activeVoiceCount() > 0;
    timeline_.clear();

    if (data.inputParameterChanges) {
        int32 numQueues = data.inputParameterChanges->getParameterCount();
        for (int32 q = 0; q < numQueues; ++q) {
            IParamValueQueue* queue = data.inputParameterChanges->getParameterData(q);
            if (!queue) continue;
            int32 numPoints = queue->getPointCount();
            for (int32 p = 0; p < numPoints; ++p) {
                int32 sampleOffset = 0;
                ParamValue value = 0.0;
                if (queue->getPoint(p, sampleOffset, value) == kResultTrue) {
                    TimelineEvent ev;
                    ev.offset = sampleOffset;
                    ev.kind = TimelineEvent::kParam;
                    ev.paramId = static_cast<ParamID>(queue->getParameterId());
                    ev.norm = value;
                    timeline_.push_back(ev);
                }
            }
        }
    }

    if (data.inputEvents) {
        int32 numEvents = data.inputEvents->getEventCount();
        for (int32 e = 0; e < numEvents; ++e) {
            Event event{};
            if (data.inputEvents->getEvent(e, event) != kResultTrue) continue;
            TimelineEvent te;
            te.offset = event.sampleOffset;
            switch (event.type) {
                case Event::kNoteOnEvent:
                    te.kind = TimelineEvent::kNoteOn;
                    te.pitch = event.noteOn.pitch;
                    te.velocity = event.noteOn.velocity;
                    te.tuning = event.noteOn.tuning / 100.f; // cents -> semitones
                    te.noteId = event.noteOn.noteId;
                    timeline_.push_back(te);
                    break;
                case Event::kNoteOffEvent:
                    te.kind = TimelineEvent::kNoteOff;
                    te.pitch = event.noteOff.pitch;
                    te.noteId = event.noteOff.noteId;
                    timeline_.push_back(te);
                    break;
                case Event::kNoteExpressionValueEvent:
                    if (event.noteExpressionValue.typeId == kTuningTypeID) {
                        te.kind = TimelineEvent::kTuning;
                        te.noteId = event.noteExpressionValue.noteId;
                        te.tuning = static_cast<float>(240.0 * (event.noteExpressionValue.value - 0.5));
                        timeline_.push_back(te);
                    }
                    break;
                default:
                    break;
            }
        }
    }

    std::stable_sort(timeline_.begin(), timeline_.end(),
                     [](const TimelineEvent& a, const TimelineEvent& b) { return a.offset < b.offset; });

    float* outL = nullptr;
    float* outR = nullptr;
    if (data.numOutputs > 0 && data.outputs[0].numChannels >= 2) {
        if (data.symbolicSampleSize == kSample32) {
            outL = data.outputs[0].channelBuffers32[0];
            outR = data.outputs[0].channelBuffers32[1];
        } else {
            if (static_cast<int32>(tempL_.size()) < numSamples) {
                tempL_.resize(numSamples);
                tempR_.resize(numSamples);
            }
            outL = tempL_.data();
            outR = tempR_.data();
        }
    }

    int32 cursor = 0;
    for (const auto& ev : timeline_) {
        int32 target = std::clamp(ev.offset, 0, numSamples);
        if (target > cursor && outL) {
            renderSegment(outL + cursor, outR + cursor, target - cursor, data.processContext);
        }
        cursor = target;
        switch (ev.kind) {
            case TimelineEvent::kParam:
                applyParameter(ev.paramId, ev.norm);
                break;
            case TimelineEvent::kNoteOn:
                engine_.noteOn(ev.pitch, ev.velocity, ev.tuning, ev.noteId);
                break;
            case TimelineEvent::kNoteOff:
                engine_.noteOff(ev.pitch);
                break;
            case TimelineEvent::kTuning:
                engine_.setNoteTuning(ev.noteId, ev.tuning);
                break;
        }
    }
    if (cursor < numSamples && outL) {
        renderSegment(outL + cursor, outR + cursor, numSamples - cursor, data.processContext);
    }

    if (data.symbolicSampleSize == kSample64 && outL && data.numOutputs > 0 && data.outputs[0].numChannels >= 2) {
        double* dstL = data.outputs[0].channelBuffers64[0];
        double* dstR = data.outputs[0].channelBuffers64[1];
        for (int32 s = 0; s < numSamples; ++s) {
            dstL[s] = static_cast<double>(outL[s]);
            dstR[s] = static_cast<double>(outR[s]);
        }
    }

    if (outL && outR && numSamples > 0) {
        float peakL = 0.f;
        float peakR = 0.f;
        for (int32 s = 0; s < numSamples; ++s) {
            peakL = std::max(peakL, std::abs(outL[s]));
            peakR = std::max(peakR, std::abs(outR[s]));
            scopeAccum_ += 0.5f * (outL[s] + outR[s]);
            if (++scopeDecim_ >= kScopeStride) {
                scopeFrame_[scopeFill_++] = scopeAccum_ / static_cast<float>(kScopeStride);
                scopeAccum_ = 0.f;
                scopeDecim_ = 0;
                if (scopeFill_ >= kScopeSamples) {
                    sendOutputScope();
                    scopeFill_ = 0;
                }
            }
        }
        sendOutputLevels(peakL, peakR);
    }

    if (data.numOutputs > 0) {
        data.outputs[0].silenceFlags = (!hadVoices && timeline_.empty()) ? ~static_cast<uint64>(0) : 0;
    }
    return kResultTrue;
}

void YarrrGnomeProcessor::sendOutputLevels(float leftPeak, float rightPeak) {
    IMessage* message = allocateMessage();
    if (!message) return;
    message->setMessageID("OutputLevel");
    if (IAttributeList* attrs = message->getAttributes()) {
        attrs->setFloat("L", static_cast<double>(leftPeak));
        attrs->setFloat("R", static_cast<double>(rightPeak));
    }
    sendMessage(message);
    message->release();
}

void YarrrGnomeProcessor::sendOutputScope() {
    IMessage* message = allocateMessage();
    if (!message) return;
    message->setMessageID("OutputScope");
    if (IAttributeList* attrs = message->getAttributes()) {
        attrs->setBinary("Samples", scopeFrame_.data(),
                         static_cast<uint32>(scopeFrame_.size() * sizeof(float)));
    }
    sendMessage(message);
    message->release();
}

void YarrrGnomeProcessor::sendGenScope(int gen, const float* samples) {
    if (!samples) return;
    IMessage* message = allocateMessage();
    if (!message) return;
    message->setMessageID("GenScope");
    if (IAttributeList* attrs = message->getAttributes()) {
        attrs->setInt("Index", static_cast<int64>(gen));
        attrs->setBinary("Samples", samples,
                         static_cast<uint32>(yarrrgnome::kScopeSamples * sizeof(float)));
    }
    sendMessage(message);
    message->release();
}

} // namespace Vst
} // namespace Steinberg
