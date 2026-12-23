#include "parameters.h"
#include "state.h"
#include "synth.h"
#include "wavetables.h"

#include <algorithm>
#include <cmath>
#include <complex>
#include <cstdio>
#include <cstring>
#include <string>
#include <utility>
#include <vector>

namespace {

int gFailures = 0;

void check(bool ok, const std::string& label) {
    std::printf("  %s: %s\n", ok ? "ok" : "FAIL", label.c_str());
    if (!ok) ++gFailures;
    std::fflush(stdout);
}

void checkNear(double value, double expected, double tol, const std::string& label) {
    bool ok = std::abs(value - expected) <= tol;
    std::printf("  %s: %s (got %.6f, expected %.6f +/- %.6f)\n",
                ok ? "ok" : "FAIL", label.c_str(), value, expected, tol);
    if (!ok) ++gFailures;
    std::fflush(stdout);
}

void set(yarrrgnome::ParamValues& p, yarrrgnome::ParamID id, double plain) {
    p.setPlain(id, plain);
}

struct Buffers {
    std::vector<float> l, r;
    explicit Buffers(int n) : l(n, 0.f), r(n, 0.f) {}
};

float peak(const std::vector<float>& v) {
    float p = 0.f;
    for (float x : v) p = std::max(p, std::abs(x));
    return p;
}

int argmaxAbs(const std::vector<float>& v, int from = 0, int to = -1) {
    if (to < 0) to = static_cast<int>(v.size());
    int best = from;
    for (int i = from + 1; i < to; ++i) {
        if (std::abs(v[i]) > std::abs(v[best])) best = i;
    }
    return best;
}

int argmax(const std::vector<float>& v, int from = 0, int to = -1) {
    if (to < 0) to = static_cast<int>(v.size());
    int best = from;
    for (int i = from + 1; i < to; ++i) {
        if (v[i] > v[best]) best = i;
    }
    return best;
}

float rms(const std::vector<float>& v, int from = 0, int to = -1) {
    if (to < 0) to = static_cast<int>(v.size());
    double sum = 0.0;
    for (int i = from; i < to; ++i) sum += static_cast<double>(v[i]) * v[i];
    return static_cast<float>(std::sqrt(sum / std::max(1, to - from)));
}

constexpr float kSr = 48000.f;

yarrrgnome::ParamValues baseParams() {
    yarrrgnome::ParamValues p;
    set(p, yarrrgnome::pAmpAttack, 0.f);
    set(p, yarrrgnome::pAmpDecay, 0.f);
    set(p, yarrrgnome::pAmpSustain, 1.f);
    set(p, yarrrgnome::pAmpRelease, 10.f);
    set(p, yarrrgnome::pMasterVolume, 1.f);
    set(p, yarrrgnome::pFilterCutoff, 20000.f);
    set(p, yarrrgnome::pFilterResonance, 0.707f);
    set(p, yarrrgnome::pFilterEnvAmount, 0.f);
    set(p, yarrrgnome::pFilterType, 0);
    set(p, yarrrgnome::pVelToAmp, 0.f);
    set(p, yarrrgnome::pVelToCutoff, 0.f);
    return p;
}

void renderNote(yarrrgnome::SynthEngine& engine, Buffers& buf, int note = 69,
                float velocity = 1.f, int offset = 0) {
    std::fill(buf.l.begin(), buf.l.end(), 0.f);
    std::fill(buf.r.begin(), buf.r.end(), 0.f);
    engine.allNotesOff();
    engine.noteOn(note, velocity, 0.f, 1);
    yarrrgnome::SynthContext ctx{kSr, 120.f};
    engine.render(buf.l.data() + offset, buf.r.data() + offset,
                  static_cast<int>(buf.l.size()) - offset, ctx);
}

// Minimal in-memory IBStream used to exercise YRGN state round-trips without
// pulling the full VST3 SDK into the DSP test executable.
class MemoryStream : public Steinberg::IBStream {
public:
    std::vector<unsigned char> bytes;
    size_t pos = 0;

    Steinberg::tresult PLUGIN_API queryInterface(const Steinberg::TUID, void** obj) override {
        if (obj) *obj = nullptr;
        return Steinberg::kNoInterface;
    }
    Steinberg::uint32 PLUGIN_API addRef() override { return 1; }
    Steinberg::uint32 PLUGIN_API release() override { return 1; }

    Steinberg::tresult PLUGIN_API read(void* buffer, Steinberg::int32 numBytes,
                                       Steinberg::int32* numBytesRead) override {
        if (numBytes < 0) return Steinberg::kResultFalse;
        const size_t want = static_cast<size_t>(numBytes);
        const size_t avail = bytes.size() > pos ? bytes.size() - pos : 0;
        const size_t n = std::min(want, avail);
        if (n > 0 && buffer) std::memcpy(buffer, bytes.data() + pos, n);
        pos += n;
        if (numBytesRead) *numBytesRead = static_cast<Steinberg::int32>(n);
        return n == want ? Steinberg::kResultTrue : Steinberg::kResultFalse;
    }

    Steinberg::tresult PLUGIN_API write(void* buffer, Steinberg::int32 numBytes,
                                        Steinberg::int32* numBytesWritten) override {
        if (numBytes < 0) return Steinberg::kResultFalse;
        const size_t n = static_cast<size_t>(numBytes);
        if (pos + n > bytes.size()) bytes.resize(pos + n);
        if (n > 0 && buffer) std::memcpy(bytes.data() + pos, buffer, n);
        pos += n;
        if (numBytesWritten) *numBytesWritten = static_cast<Steinberg::int32>(n);
        return Steinberg::kResultTrue;
    }

    Steinberg::tresult PLUGIN_API seek(Steinberg::int64 offset, Steinberg::int32 mode,
                                       Steinberg::int64* result = nullptr) override {
        Steinberg::int64 base = 0;
        if (mode == kIBSeekSet) base = 0;
        else if (mode == kIBSeekCur) base = static_cast<Steinberg::int64>(pos);
        else if (mode == kIBSeekEnd) base = static_cast<Steinberg::int64>(bytes.size());
        else return Steinberg::kResultFalse;
        const Steinberg::int64 target = base + offset;
        if (target < 0) return Steinberg::kResultFalse;
        pos = static_cast<size_t>(target);
        if (result) *result = target;
        return Steinberg::kResultTrue;
    }

    Steinberg::tresult PLUGIN_API tell(Steinberg::int64* result) override {
        if (!result) return Steinberg::kResultFalse;
        *result = static_cast<Steinberg::int64>(pos);
        return Steinberg::kResultTrue;
    }
};

// Hann-windowed DFT magnitude power in a frequency band (used for alias checks).
// The Hann window suppresses leakage from the strong fundamental into the
// sub-fundamental band so that true aliased partials stand out.
double bandPower(const std::vector<float>& signal, float sr, float loHz, float hiHz) {
    const int N = static_cast<int>(signal.size());
    const double df = sr / N;
    const int k0 = std::max(1, static_cast<int>(std::ceil(loHz / df)));
    const int k1 = std::min(N / 2 - 1, static_cast<int>(std::floor(hiHz / df)));
    double sum = 0.0;
    for (int k = k0; k <= k1; ++k) {
        std::complex<double> acc(0.0, 0.0);
        const double w = -2.0 * 3.14159265358979323846 * k / N;
        for (int n = 0; n < N; ++n) {
            const double hann = 0.5 * (1.0 - std::cos(2.0 * 3.14159265358979323846 * n / (N - 1)));
            acc += static_cast<double>(signal[n]) * hann *
                   std::complex<double>(std::cos(w * n), std::sin(w * n));
        }
        sum += std::norm(acc);
    }
    return sum / (N * N);
}

} // namespace

int main() {
    using namespace yarrrgnome;

    std::printf("Yarrr Gnome DSP verification\n\n");

    // ------------------------------------------------------------------
    std::printf("[1] Wavetable bank dimensions and phase continuity\n");
    WavetableBank bank;
    bank.initialize(kSr);
    check(bank.isReady(), "bank initialized");
    checkNear(bank.shapeAt(0, 0, 0.f), bank.shapeAt(0, 0, 1.f), 1e-6,
              "mip 0 wraps continuously (phase 0 vs 1)");
    checkNear(bank.shapeAt(0, 0, 0.f), 0.f, 1e-6, "sine starts at zero crossing");
    check(bank.shapeAt(0, 0, 0.25f) > 0.999f, "sine peaks near phase 0.25");
    check(bank.shapeAt(3, 0, 0.25f) > 0.8f, "square positive in first half");
    check(bank.shapeAt(3, 0, 0.75f) < -0.8f, "square negative in second half");
    check(bank.shapeAt(2, 0, 0.1f) > 0.f && bank.shapeAt(2, 0, 0.9f) < 0.f, "saw ramp direction");
    check(std::abs(bank.shapeAt(1, 0, 0.5f)) < 0.02f, "triangle zero at phase 0.5");
    checkNear(bank.compositeAt(0.25f, 0, 0, 0.f, 0.f, 3, 3, 0.f, 0.f, 1.f, 0),
              bank.shapeAt(0, 0, 0.25f), 1e-6, "compositeAt balance = 1 selects A");
    checkNear(bank.compositeAt(0.25f, 0, 0, 0.f, 0.f, 3, 3, 0.f, 0.f, 0.f, 0),
              bank.shapeAt(3, 0, 0.25f), 1e-6, "compositeAt balance = 0 selects B");
    for (int mip = 0; mip < kNumMips; ++mip) {
        checkNear(bank.shapeAt(0, mip, 0.25f), 1.0, 1e-5, "sine mip peak consistent");
    }

    // ------------------------------------------------------------------
    std::printf("\n[2] Silence when no notes active\n");
    {
        SynthEngine engine;
        engine.initialize(kSr);
        engine.setAllParameters(baseParams());
        Buffers buf(1024);
        SynthContext ctx{kSr, 120.f};
        engine.render(buf.l.data(), buf.r.data(), 1024, ctx);
        checkNear(peak(buf.l), 0.0, 1e-9, "silent left output");
        checkNear(peak(buf.r), 0.0, 1e-9, "silent right output");
    }

    // ------------------------------------------------------------------
    std::printf("\n[3] Sine + Sine at center balance: peak 1.0, no boost\n");
    {
        SynthEngine engine;
        engine.initialize(kSr);
        auto p = baseParams();
        set(p, pAStartShape, 0); set(p, pAEndShape, 0); set(p, pAMorph, 0.f);
        set(p, pBStartShape, 0); set(p, pBEndShape, 0); set(p, pBMorph, 0.f);
        set(p, pBalance, 0.5f);
        set(p, pAPhase, 0.f); set(p, pBPhase, 0.f);
        engine.setAllParameters(p);
        Buffers buf(4096);
        renderNote(engine, buf);
        checkNear(peak(buf.l), 1.0, 0.01, "peak equals 1.0 (exact average, not equal-power)");
        checkNear(rms(buf.l, 256, 4096), 0.7071, 0.02, "RMS equals sine RMS");
    }

    // ------------------------------------------------------------------
    std::printf("\n[4] 0 / 180 degree phase cancellation\n");
    {
        SynthEngine engine;
        engine.initialize(kSr);
        auto p = baseParams();
        set(p, pAStartShape, 0); set(p, pAEndShape, 0);
        set(p, pBStartShape, 0); set(p, pBEndShape, 0);
        set(p, pBalance, 0.5f);
        set(p, pAPhase, 0.f); set(p, pBPhase, 180.f);
        engine.setAllParameters(p);
        Buffers buf(2048);
        renderNote(engine, buf);
        checkNear(peak(buf.l), 0.0, 1e-4, "two identical sines 180 deg apart cancel");
    }

    // ------------------------------------------------------------------
    std::printf("\n[5] Balance 100%% / 0%% isolates generator A / B\n");
    {
        auto p = baseParams();
        set(p, pAStartShape, 0); set(p, pAEndShape, 0);
        set(p, pBStartShape, 3); set(p, pBEndShape, 3);
        set(p, pAPhase, 0.f); set(p, pBPhase, 90.f);

        set(p, pBalance, 1.0f);
        SynthEngine engineA;
        engineA.initialize(kSr);
        engineA.setAllParameters(p);
        Buffers bufA(2048);
        renderNote(engineA, bufA);
        checkNear(peak(bufA.l), 1.0, 0.02, "balance 100% gives pure sine A");
        check(std::abs(bufA.l[0]) < 0.01f, "sine A starts at zero crossing");

        set(p, pBalance, 0.0f);
        SynthEngine engineB;
        engineB.initialize(kSr);
        engineB.setAllParameters(p);
        Buffers bufB(2048);
        renderNote(engineB, bufB);
        check(peak(bufB.l) > 0.8f, "balance 0% gives square B");
        check(bufB.l[16] > 0.7f, "square B phase 90 deg starts high");
    }

    // ------------------------------------------------------------------
    std::printf("\n[6] Center balance equals exact (A+B)/2\n");
    {
        auto p = baseParams();
        set(p, pAStartShape, 0); set(p, pAEndShape, 0);
        set(p, pBStartShape, 3); set(p, pBEndShape, 3);
        set(p, pAPhase, 0.f); set(p, pBPhase, 90.f);
        SynthEngine engine;
        engine.initialize(kSr);
        Buffers bufA(2048), bufB(2048), bufMix(2048);
        set(p, pBalance, 1.0f); engine.setAllParameters(p); renderNote(engine, bufA);
        set(p, pBalance, 0.0f); engine.setAllParameters(p); renderNote(engine, bufB);
        set(p, pBalance, 0.5f); engine.setAllParameters(p); renderNote(engine, bufMix);
        float maxErr = 0.f;
        for (int i = 0; i < 2048; ++i) {
            maxErr = std::max(maxErr, std::abs(bufMix.l[i] - 0.5f * (bufA.l[i] + bufB.l[i])));
        }
        check(maxErr < 1e-5f, "center balance matches exact 50/50 average per sample");
    }

    // ------------------------------------------------------------------
    std::printf("\n[7] Morph interpolation and phase offset at note-on\n");
    {
        SynthEngine engine;
        engine.initialize(kSr);
        auto p = baseParams();
        set(p, pAStartShape, 0); set(p, pAEndShape, 3);
        set(p, pBStartShape, 0); set(p, pBEndShape, 0);
        set(p, pBalance, 1.0f);
        set(p, pAMorph, 0.0f);
        engine.setAllParameters(p);
        Buffers sineBuf(1024);
        renderNote(engine, sineBuf);
        set(p, pAMorph, 1.0f);
        engine.setAllParameters(p);
        Buffers squareBuf(1024);
        renderNote(engine, squareBuf);
        checkNear(rms(sineBuf.l), 0.7071f, 0.02f, "morph 0 = sine RMS");
        check(rms(squareBuf.l) > rms(sineBuf.l), "morph 1 = square is richer than sine");

        // Phase offset snapshots at note-on (A4 = 440 Hz, quarter cycle ~= 27 samples)
        set(p, pAStartShape, 0); set(p, pAEndShape, 0);
        set(p, pAPhase, 90.f);
        engine.setAllParameters(p);
        Buffers phased(1024);
        renderNote(engine, phased, 69);
        check(argmaxAbs(phased.l, 0, 100) < 4, "A phase 90 deg peaks at note-on");

        set(p, pAPhase, 0.f);
        engine.setAllParameters(p);
        Buffers unphased(1024);
        renderNote(engine, unphased, 69);
        const int peakSample = argmax(unphased.l, 0, 100);
        std::printf("    A phase 0 deg peak at sample %d (%.5f), first8:",
                    peakSample, unphased.l[peakSample]);
        for (int i = 0; i < 8; ++i) std::printf(" %.5f", unphased.l[i]);
        std::printf("\n");
        check(peakSample > 20 && peakSample < 32, "A phase 0 deg peaks at quarter cycle");

        // Changing phase while a note is sounding must not shift the running phase.
        Buffers held(1024);
        engine.allNotesOff();
        engine.noteOn(69, 1.f, 0.f, 1);
        SynthContext ctx{kSr, 120.f};
        engine.render(held.l.data(), held.r.data(), 512, ctx);
        set(p, pAPhase, 180.f);
        engine.setParameter(pAPhase, plainToNormalized(pAPhase, 180.f));
        engine.render(held.l.data() + 512, held.r.data() + 512, 512, ctx);
        // Render the reference with the phase knob back at 0 deg (the value at note-on).
        set(p, pAPhase, 0.f);
        engine.setAllParameters(p);
        Buffers reference(1024);
        renderNote(engine, reference, 69);
        check(std::abs(held.l[600] - reference.l[600]) < 1e-4f,
              "live phase knob does not retroactively shift sounding voice");
    }

    // ------------------------------------------------------------------
    std::printf("\n[8] Band limiting: no aliasing at high notes for saw/square\n");
    {
        // MIDI 100 = E7 = 2637 Hz. A naive 256-harmonic table folds dozens of
        // harmonics below the fundamental; a band-limited mip leaves that region clean.
        const float f0 = 440.f * std::pow(2.f, (100.f - 69.f) / 12.f);
        auto subFundamentalRatio = [&](int shape) {
            SynthEngine engine;
            engine.initialize(kSr);
            auto p = baseParams();
            set(p, pAStartShape, shape); set(p, pAEndShape, shape);
            set(p, pBalance, 1.0f);
            engine.setAllParameters(p);
            Buffers buf(4096);
            renderNote(engine, buf, 100);
            // Skip first 64 samples to avoid filter startup transient.
            std::vector<float> steady(buf.l.begin() + 64, buf.l.end());
            double sub = bandPower(steady, kSr, 20.f, 0.45f * f0);
            double fundamental = bandPower(steady, kSr, 0.8f * f0, 1.2f * f0);
            return sub / std::max(1e-12, fundamental);
        };
        double sawSub = subFundamentalRatio(kSaw);
        double sqrSub = subFundamentalRatio(kSquare);
        double revSub = subFundamentalRatio(kRevSaw);
        double superSub = subFundamentalRatio(kSuperSaw);
        std::printf("    E7 sub-fundamental / fundamental: saw=%.8f square=%.8f revSaw=%.8f superSaw=%.8f\n",
                    sawSub, sqrSub, revSub, superSub);
        check(sawSub < 0.001, "high saw has no aliased sub-fundamental energy");
        check(sqrSub < 0.001, "high square has no aliased sub-fundamental energy");
        check(revSub < 0.001, "high reverse saw has no aliased sub-fundamental energy");
        check(superSub < 0.001, "high super saw has no aliased sub-fundamental energy");
    }

    // ------------------------------------------------------------------
    std::printf("\n[9] Polyphony and note release\n");
    {
        SynthEngine engine;
        engine.initialize(kSr);
        auto p = baseParams();
        set(p, pAmpRelease, 20.f);
        engine.setAllParameters(p);
        engine.allNotesOff();
        engine.noteOn(60, 1.f, 0.f, 1);
        engine.noteOn(64, 1.f, 0.f, 2);
        engine.noteOn(67, 1.f, 0.f, 3);
        check(engine.activeVoiceCount() == 3, "three simultaneous voices");
        Buffers buf(8192);
        SynthContext ctx{kSr, 120.f};
        engine.render(buf.l.data(), buf.r.data(), 2048, ctx);
        check(peak(buf.l) > 0.5f, "chord produces audio");
        engine.noteOff(60);
        engine.noteOff(64);
        engine.noteOff(67);
        engine.render(buf.l.data(), buf.r.data(), 4096, ctx);
        check(engine.activeVoiceCount() == 0, "voices expire after release");
        engine.render(buf.l.data(), buf.r.data(), 4096, ctx);
        checkNear(peak(buf.l), 0.0, 1e-4, "output fades to silence after release");
    }

    // ------------------------------------------------------------------
    std::printf("\n[10] Voice stealing caps at 12\n");
    {
        SynthEngine engine;
        engine.initialize(kSr);
        engine.setAllParameters(baseParams());
        for (int n = 0; n < 20; ++n) engine.noteOn(40 + n, 1.f, 0.f, n + 1);
        check(engine.activeVoiceCount() == kMaxVoices, "active voices capped at kMaxVoices");
    }

    // ------------------------------------------------------------------
    std::printf("\n[11] Filter modes and ADSR envelope behavior\n");
    {
        auto filterEnergy = [&](int type, float cutoff) {
            SynthEngine engine;
            engine.initialize(kSr);
            auto p = baseParams();
            set(p, pAStartShape, kSaw); set(p, pAEndShape, kSaw);
            set(p, pBalance, 1.0f);
            set(p, pFilterType, type);
            set(p, pFilterCutoff, cutoff);
            set(p, pFilterResonance, 0.707f);
            engine.setAllParameters(p);
            Buffers buf(2048);
            renderNote(engine, buf, 60);
            return rms(buf.l, 512, 2048);
        };
        float lpLow = filterEnergy(kLowPass, 100.f);
        float lpHigh = filterEnergy(kLowPass, 18000.f);
        float hpLow = filterEnergy(kHighPass, 300.f);
        float hpHigh = filterEnergy(kHighPass, 18000.f);
        float bpMid = filterEnergy(kBandPass, 261.6f);
        std::printf("    LP@100=%.4f LP@18k=%.4f HP@300=%.4f HP@18k=%.4f BP@261=%.4f\n",
                    lpLow, lpHigh, hpLow, hpHigh, bpMid);
        check(lpLow < lpHigh * 0.5f, "low pass at 100 Hz attenuates saw");
        check(hpLow > hpHigh * 2.f, "high pass at 300 Hz passes more than at 18 kHz");
        check(bpMid > 0.01f, "band pass at fundamental passes audio");

        SynthEngine engine;
        engine.initialize(kSr);
        auto p = baseParams();
        set(p, pAmpAttack, 100.f);
        set(p, pAmpDecay, 100.f);
        set(p, pAmpSustain, 0.5f);
        set(p, pAmpRelease, 100.f);
        engine.setAllParameters(p);
        Buffers buf(16384);
        engine.allNotesOff();
        engine.noteOn(60, 1.f, 0.f, 1);
        SynthContext ctx{kSr, 120.f};
        engine.render(buf.l.data(), buf.r.data(), 16384, ctx);
        float early = rms(buf.l, 0, 480);
        float peakRms = rms(buf.l, 4000, 4800);
        float sustain = rms(buf.l, 12000, 16000);
        std::printf("    env: early=%.4f peak=%.4f sustain=%.4f\n", early, peakRms, sustain);
        check(early < peakRms, "attack ramps up");
        check(sustain < peakRms && sustain > peakRms * 0.3f, "decay settles toward sustain");
    }

    // ------------------------------------------------------------------
    std::printf("\n[12] LFO modulation of morph and balance\n");
    {
        auto modRms = [&](float lfoRate, float amount, bool toBalance) {
            SynthEngine engine;
            engine.initialize(kSr);
            auto p = baseParams();
            set(p, pAStartShape, 0); set(p, pAEndShape, 0);
            set(p, pBStartShape, 0); set(p, pBEndShape, 0);
            set(p, pAPhase, 0.f); set(p, pBPhase, 180.f);
            set(p, pBalance, 0.5f);
            set(p, pLfo1Rate, lfoRate);
            set(p, pLfo1Shape, 0);
            if (toBalance) set(p, pLfo1ToBalance, amount);
            else set(p, pLfo1ToMorphA, amount);
            engine.setAllParameters(p);
            Buffers buf(8192);
            renderNote(engine, buf);
            return rms(buf.l, 1024, 8192);
        };
        float bal = modRms(4.f, 0.5f, true);
        float morph = modRms(4.f, 0.5f, false);
        check(bal > 0.05f, "LFO -> balance breaks phase cancellation");
        check(morph < 1e-6f, "LFO -> morphA does not break identical-sine cancellation");
    }

    // ------------------------------------------------------------------
    std::printf("\n[13] Parameter tables cover all IDs\n");
    {
        check(kNumParams == 55, "parameter count is 55");
        bool valid = true;
        for (ParamID id = 0; id < kNumParams; ++id) {
            const auto& info = paramInfo(id);
            if (info.minPlain >= info.maxPlain || info.defaultPlain < info.minPlain ||
                info.defaultPlain > info.maxPlain) valid = false;
            const double expectedNorm = info.isDiscrete && info.numSteps > 1
                ? static_cast<double>(std::lround(0.37 * (info.numSteps - 1))) / (info.numSteps - 1)
                : 0.37;
            if (std::abs(plainToNormalized(id, normalizedToPlain(id, 0.37)) - expectedNorm) > 1e-6) {
                std::printf("    round-trip mismatch id=%u (%s): got %.8f expected %.8f\n",
                            id, info.name, plainToNormalized(id, normalizedToPlain(id, 0.37)), expectedNorm);
                valid = false;
            }
            if (formatParamValue(id, info.defaultPlain).empty()) valid = false;
        }
        check(valid, "all parameter ranges/defaults/round-trips/format strings valid");
    }

    // ------------------------------------------------------------------
    std::printf("\n[14] Per-generator blank gaps between wave cycles\n");
    {
        auto renderParams = [&](const ParamValues& p, int len, int note = 69) {
            SynthEngine engine;
            engine.initialize(kSr);
            engine.setAllParameters(p);
            Buffers buf(len);
            renderNote(engine, buf, note);
            return buf;
        };
        auto rangePeak = [](const std::vector<float>& v, int a, int b) {
            float m = 0.f;
            for (int i = a; i < b && i < static_cast<int>(v.size()); ++i) {
                m = std::max(m, std::abs(v[i]));
            }
            return m;
        };
        auto firstAbove = [](const std::vector<float>& v, int from, float threshold) {
            for (int i = from; i < static_cast<int>(v.size()); ++i) {
                if (std::abs(v[i]) > threshold) return i;
            }
            return -1;
        };

        // A4 = 440 Hz at 48 kHz -> one wave cycle is 109.09 samples.
        auto makeParams = [&](float blankA, float blankB, float balance) {
            auto p = baseParams();
            set(p, pAStartShape, kSine); set(p, pAEndShape, kSine);
            set(p, pBStartShape, kSine); set(p, pBEndShape, kSine);
            set(p, pBalance, balance);
            set(p, pAPhase, 0.f); set(p, pBPhase, 0.f);
            set(p, pABlank, blankA); set(p, pBBlank, blankB);
            return p;
        };

        // blank = 0: continuous waveform, no gap
        Buffers noGap = renderParams(makeParams(0.f, 0.f, 1.f), 4800);
        check(rangePeak(noGap.l, 120, 210) > 0.5f, "blank 0% keeps the wave continuous");
        const float rmsNoGap = rms(noGap.l, 1024, 4800);

        // blank = 1.0: 1 cycle on, 1 cycle silent, repeat rate halved
        Buffers fullGap = renderParams(makeParams(1.f, 0.f, 1.f), 4800);
        check(rangePeak(fullGap.l, 140, 210) < 0.01f, "blank 100% silences generator A for one full wave length");
        check(rangePeak(fullGap.l, 240, 320) > 0.5f, "generator A plays again after the gap");
        int onset1 = firstAbove(fullGap.l, 130, 0.05f);
        int onset2 = firstAbove(fullGap.l, onset1 + 120, 0.05f);
        std::printf("    blank 100%% onsets: %d, %d (expected ~220, ~439)\n", onset1, onset2);
        check(onset1 > 214 && onset1 < 230, "second cycle starts after 2 wave lengths (blank 100%)");
        check(onset2 > 430 && onset2 < 450, "third cycle starts after another 2 wave lengths");
        const float rmsFullGap = rms(fullGap.l, 1024, 4800);
        checkNear(rmsFullGap / rmsNoGap, 0.7071, 0.08, "blank 100% halves average power (50% duty)");

        // blank = 0.5: half a cycle of silence between cycles
        Buffers halfGap = renderParams(makeParams(0.5f, 0.f, 1.f), 4800);
        check(rangePeak(halfGap.l, 130, 160) < 0.01f, "blank 50% silences generator A during the gap");
        int halfOnset = firstAbove(halfGap.l, 120, 0.05f);
        std::printf("    blank 50%% onset: %d (expected ~164)\n", halfOnset);
        check(halfOnset > 158 && halfOnset < 172, "blank 50% second cycle starts after 1.5 wave lengths");

        // B's blank only affects B; A-only output is unaffected by B blank
        Buffers bGap = renderParams(makeParams(0.f, 1.f, 0.f), 4800);
        check(rangePeak(bGap.l, 140, 210) < 0.01f, "blank 100% silences generator B during the gap");
        check(rangePeak(bGap.l, 240, 320) > 0.5f, "generator B plays again after the gap");
        Buffers aOnlyBBlank = renderParams(makeParams(0.f, 1.f, 1.f), 4800);
        check(rangePeak(aOnlyBBlank.l, 140, 210) > 0.5f, "B blank does not affect generator A");

        // Balance averaging still holds when one generator is blanked.
        auto p = baseParams();
        set(p, pAStartShape, kSine); set(p, pAEndShape, kSine);
        set(p, pBStartShape, kSquare); set(p, pBEndShape, kSquare);
        set(p, pAPhase, 0.f); set(p, pBPhase, 90.f);
        set(p, pABlank, 0.5f); set(p, pBBlank, 0.f);

        set(p, pBalance, 1.0f);
        Buffers bufA = renderParams(p, 2048);
        set(p, pBalance, 0.0f);
        Buffers bufB = renderParams(p, 2048);
        set(p, pBalance, 0.5f);
        Buffers bufMix = renderParams(p, 2048);
        float maxErr = 0.f;
        for (int i = 0; i < 2048; ++i) {
            maxErr = std::max(maxErr, std::abs(bufMix.l[i] - 0.5f * (bufA.l[i] + bufB.l[i])));
        }
        check(maxErr < 1e-4f, "center balance averages post-blank A and B per sample");
        check(rangePeak(bufA.l, 130, 160) < 0.01f, "blanked generator A gap present in A-only render");
    }

    // ------------------------------------------------------------------
    std::printf("\n[15] Reverse Saw and static Super Saw shapes\n");
    {
        bool exactInverse = true;
        for (int mip = 0; mip < kNumMips; ++mip) {
            for (int k = 0; k < 16; ++k) {
                const float ph = static_cast<float>(k) / 16.f + 0.013f;
                if (std::abs(bank.shapeAt(kRevSaw, mip, ph) + bank.shapeAt(kSaw, mip, ph)) > 1e-5f) {
                    exactInverse = false;
                }
            }
        }
        check(exactInverse, "reverse saw is the exact negation of saw at every mip");
        check(bank.shapeAt(kRevSaw, 0, 0.1f) < -0.05f && bank.shapeAt(kRevSaw, 0, 0.9f) > 0.05f,
              "reverse saw ramps upward (opposite of saw)");
        checkNear(bank.shapeAt(kRevSaw, 0, 0.f), 0.f, 1e-6, "reverse saw starts at zero crossing");

        auto tableStat = [&](int shape, bool diffWithSaw) {
            double sum = 0.0;
            double diff = 0.0;
            double peakVal = 0.0;
            const int n = 512;
            for (int i = 0; i < n; ++i) {
                const float ph = static_cast<float>(i) / n;
                const double s = bank.shapeAt(shape, 0, ph);
                sum += s * s;
                peakVal = std::max(peakVal, std::abs(s));
                if (diffWithSaw) {
                    const double d = s - bank.shapeAt(kSaw, 0, ph);
                    diff += d * d;
                }
            }
            return std::pair<double, double>(
                std::sqrt(sum / n),
                diffWithSaw ? std::sqrt(diff / n) : peakVal);
        };
        auto ssStat = tableStat(kSuperSaw, true);
        check(ssStat.first > 0.3, "super saw is non-silent and harmonically rich");
        check(ssStat.second > 0.05, "super saw timbre differs from plain saw");
        {
            float p0 = 0.f;
            for (int i = 0; i < 512; ++i) {
                p0 = std::max(p0, std::abs(bank.shapeAt(kSuperSaw, 0, static_cast<float>(i) / 512.f)));
            }
            checkNear(p0, 1.0, 0.02, "super saw mip 0 normalized to full scale");
        }

        check(formatParamValue(pAStartShape, kRevSaw) == "Reverse Saw", "reverse saw display name");
        check(formatParamValue(pAStartShape, kSuperSaw) == "Super Saw", "super saw display name");

        auto renderMorph = [&](float morph) {
            SynthEngine engine;
            engine.initialize(kSr);
            auto p = baseParams();
            set(p, pAStartShape, kRevSaw); set(p, pAEndShape, kSuperSaw);
            set(p, pBStartShape, kSine); set(p, pBEndShape, kSine);
            set(p, pBalance, 1.0f);
            set(p, pAMorph, morph);
            engine.setAllParameters(p);
            Buffers buf(2048);
            renderNote(engine, buf);
            return buf;
        };
        Buffers revBuf = renderMorph(0.f);
        Buffers superBuf = renderMorph(1.f);
        Buffers midBuf = renderMorph(0.5f);
        check(peak(revBuf.l) > 0.5f && peak(superBuf.l) > 0.5f,
              "new shapes both render audio as morph endpoints");
        float endpointDiff = 0.f;
        float midErr = 0.f;
        for (int i = 0; i < 2048; ++i) {
            endpointDiff = std::max(endpointDiff, std::abs(revBuf.l[i] - superBuf.l[i]));
            midErr = std::max(midErr, std::abs(midBuf.l[i] - 0.5f * (revBuf.l[i] + superBuf.l[i])));
        }
        check(endpointDiff > 0.1f, "morphing changes output between reverse saw and super saw");
        check(midErr < 1e-4f, "morph midpoint is the linear blend of new shapes");
    }

    // ------------------------------------------------------------------
    std::printf("\n[16] Filter key tracking invert toggle\n");
    {
        auto renderSaw = [&](int note, double invert) {
            SynthEngine engine;
            engine.initialize(kSr);
            auto p = baseParams();
            set(p, pAStartShape, kSaw); set(p, pAEndShape, kSaw);
            set(p, pBalance, 1.0f);
            set(p, pFilterCutoff, 1000.f);
            set(p, pFilterResonance, 0.707f);
            set(p, pFilterEnvAmount, 0.f);
            set(p, pFilterKeyTrack, 1.0f);
            set(p, pFilterKeyTrackInvert, invert);
            engine.setAllParameters(p);
            Buffers buf(4096);
            renderNote(engine, buf, note);
            return buf;
        };
        Buffers highNormalBuf = renderSaw(84, 0.0);
        Buffers highInvertBuf = renderSaw(84, 1.0);
        Buffers lowNormalBuf = renderSaw(48, 0.0);
        Buffers lowInvertBuf = renderSaw(48, 1.0);
        std::vector<float> hn(highNormalBuf.l.begin() + 256, highNormalBuf.l.end());
        std::vector<float> hi(highInvertBuf.l.begin() + 256, highInvertBuf.l.end());
        std::vector<float> ln(lowNormalBuf.l.begin() + 256, lowNormalBuf.l.end());
        std::vector<float> li(lowInvertBuf.l.begin() + 256, lowInvertBuf.l.end());

        const double highNormalF = bandPower(hn, kSr, 900.f, 1200.f);
        const double highInvertF = bandPower(hi, kSr, 900.f, 1200.f);
        const double lowNormalHi = bandPower(ln, kSr, 1000.f, 3000.f);
        const double lowInvertHi = bandPower(li, kSr, 1000.f, 3000.f);
        std::printf("    high note fundamental power: normal=%.6g inverted=%.6g\n",
                    highNormalF, highInvertF);
        std::printf("    low note 1-3 kHz power:       normal=%.6g inverted=%.6g\n",
                    lowNormalHi, lowInvertHi);
        check(highInvertF < highNormalF * 0.05,
              "KT invert lowers cutoff for notes above middle C");
        check(lowInvertHi > lowNormalHi * 3.0,
              "KT invert raises cutoff for notes below middle C");
        check(paramInfo(pFilterKeyTrackInvert).isDiscrete &&
              paramInfo(pFilterKeyTrackInvert).defaultPlain == 0.0,
              "KT invert defaults to off and is a discrete toggle");
        check(formatParamValue(pFilterKeyTrackInvert, 0.0) == "Off" &&
              formatParamValue(pFilterKeyTrackInvert, 1.0) == "On",
              "KT invert formats as Off / On");
    }

    // ------------------------------------------------------------------
    std::printf("\n[17] Output stage wave shaper (Drive + Soft/Hard/Fold)\n");
    {
        check(paramInfo(pOutputDrive).defaultPlain == 0.0 &&
              paramInfo(pOutputDrive).minPlain == 0.0 && paramInfo(pOutputDrive).maxPlain == 1.0,
              "output drive defaults to 0% and spans 0-100%");
        check(paramInfo(pOutputShape).isDiscrete && paramInfo(pOutputShape).defaultPlain == 0.0 &&
              paramInfo(pOutputShape).numSteps == kNumOutputShapes,
              "output shape defaults to Soft and is a 3-way discrete enum");
        check(formatParamValue(pOutputShape, kOutSoft) == "Soft" &&
              formatParamValue(pOutputShape, kOutHard) == "Hard" &&
              formatParamValue(pOutputShape, kOutFold) == "Fold",
              "output shape formats as Soft / Hard / Fold");

        auto renderShaper = [&](float master, float drive, int shape, int len = 2048) {
            SynthEngine engine;
            engine.initialize(kSr);
            auto p = baseParams();
            set(p, pAStartShape, kSine); set(p, pAEndShape, kSine);
            set(p, pBStartShape, kSine); set(p, pBEndShape, kSine);
            set(p, pBalance, 1.0f);
            set(p, pMasterVolume, master);
            set(p, pOutputDrive, drive);
            set(p, pOutputShape, shape);
            engine.setAllParameters(p);
            Buffers buf(len);
            renderNote(engine, buf);
            return buf;
        };

        // Drive 0% is the unchanged clean output regardless of selected mode.
        Buffers clean = renderShaper(0.25f, 0.f, kOutSoft);
        Buffers zeroHard = renderShaper(0.25f, 0.f, kOutHard);
        Buffers zeroFold = renderShaper(0.25f, 0.f, kOutFold);
        float zeroDiff = 0.f;
        for (int i = 0; i < 2048; ++i) {
            zeroDiff = std::max(zeroDiff, std::abs(clean.l[i] - zeroHard.l[i]));
            zeroDiff = std::max(zeroDiff, std::abs(clean.l[i] - zeroFold.l[i]));
        }
        check(zeroDiff < 1e-7f, "drive 0% leaves output unchanged in every shape mode");
        check(peak(clean.l) > 0.2f && peak(clean.l) < 0.3f,
              "reference clean signal is at the expected pre-shaper level");

        // At Drive > 0 the output must match the documented shaper curve
        // applied to the clean (post-master) signal.
        auto expectedShape = [](float c, float drive, int mode) {
            const float gain = 1.f + 9.f * drive;
            float driven = c;
            if (mode == kOutHard) driven = std::clamp(gain * c, -1.f, 1.f);
            else if (mode == kOutFold) driven = std::sin(gain * c * 1.57079632679f);
            else driven = std::tanh(gain * c) / std::tanh(gain);
            return (1.f - drive) * c + drive * driven;
        };
        const float testDrive = 0.5f;
        for (int mode = 0; mode < kNumOutputShapes; ++mode) {
            Buffers shaped = renderShaper(0.25f, testDrive, mode);
            float maxErr = 0.f;
            for (int i = 0; i < 2048; ++i) {
                const float exp = expectedShape(clean.l[i], testDrive, mode);
                maxErr = std::max(maxErr, std::abs(shaped.l[i] - exp));
            }
            const char* modeName = mode == kOutSoft ? "soft" : (mode == kOutHard ? "hard" : "fold");
            char label[96];
            std::snprintf(label, sizeof(label),
                          "%s shaper matches drive curve on post-master signal (err %.2g)",
                          modeName, static_cast<double>(maxErr));
            check(maxErr < 1e-5f, label);
        }

        // Soft saturation raises a quiet signal toward saturation without hard clipping.
        Buffers soft = renderShaper(0.25f, 1.0f, kOutSoft);
        check(peak(soft.l) > peak(clean.l) * 1.5f && peak(soft.l) <= 1.0f,
              "soft mode boosts and saturates a quiet signal within full scale");

        // Hard clip holds the output at +/-1 for a hot driven signal.
        Buffers hard = renderShaper(0.6f, 1.0f, kOutHard, 4096);
        int clipped = 0;
        bool withinUnity = true;
        for (int i = 0; i < 4096; ++i) {
            if (std::abs(hard.l[i]) > 1.0001f) withinUnity = false;
            if (std::abs(std::abs(hard.l[i]) - 1.0f) < 1e-4f) ++clipped;
        }
        Buffers cleanHot = renderShaper(0.6f, 0.f, kOutSoft, 4096);
        check(withinUnity && clipped > 100, "hard mode clips a hot signal flat at +/-1");
        check(rms(hard.l, 512, 4096) > rms(cleanHot.l, 512, 4096) * 1.5f,
              "hard mode is louder than the unshaped hot signal");

        // Fold mode folds back once the driven level passes the fold peak.
        Buffers fold = renderShaper(0.25f, 1.0f, kOutFold);
        bool foldedBack = false;
        float foldVsClean = 0.f;
        for (int i = 0; i < 2048; ++i) {
            if (std::abs(clean.l[i]) > 0.2f && clean.l[i] * fold.l[i] < -0.01f) foldedBack = true;
            foldVsClean = std::max(foldVsClean, std::abs(fold.l[i] - clean.l[i]));
        }
        check(foldedBack, "fold mode reverses polarity when driven past the fold point");
        check(foldVsClean > 0.05f, "fold mode audibly changes the waveform");

        // Shaper runs after master: zero master silences everything.
        Buffers muted = renderShaper(0.f, 1.0f, kOutFold);
        check(peak(muted.l) < 1e-7f && peak(muted.r) < 1e-7f,
              "master at 0% gives silence even at full drive");

        // Sweep all modes/drives for non-finite output.
        bool allFinite = true;
        for (int mode = 0; mode < kNumOutputShapes; ++mode) {
            for (float d : {0.f, 0.01f, 0.1f, 0.33f, 0.75f, 1.f}) {
                Buffers b = renderShaper(0.9f, d, mode, 512);
                for (int i = 0; i < 512; ++i) {
                    if (!std::isfinite(b.l[i]) || !std::isfinite(b.r[i])) allFinite = false;
                }
            }
        }
        check(allFinite, "shaper produces finite output across drive/mode sweep");
    }

    // ------------------------------------------------------------------
    std::printf("\n[18] Output stage switchable hard limiter\n");
    {
        check(paramInfo(pOutputLimiter).isDiscrete &&
              paramInfo(pOutputLimiter).defaultPlain == 0.0 &&
              paramInfo(pOutputLimiter).numSteps == 2,
              "hard limiter defaults to Off and is a discrete toggle");
        check(formatParamValue(pOutputLimiter, 0.0) == "Off" &&
              formatParamValue(pOutputLimiter, 1.0) == "On",
              "hard limiter formats as Off / On");

        auto renderLimited = [&](float master, float drive, int shape, double limiter, int len = 4096) {
            SynthEngine engine;
            engine.initialize(kSr);
            auto p = baseParams();
            set(p, pAStartShape, kSquare); set(p, pAEndShape, kSquare);
            set(p, pBStartShape, kSquare); set(p, pBEndShape, kSquare);
            set(p, pBalance, 1.0f);
            set(p, pMasterVolume, master);
            set(p, pOutputDrive, drive);
            set(p, pOutputShape, shape);
            set(p, pOutputLimiter, limiter);
            engine.setAllParameters(p);
            Buffers buf(len);
            renderNote(engine, buf);
            return buf;
        };

        // A dense chord drives the guarded pre-shaper signal above full scale.
        auto renderHot = [&](float drive, int shape, double limiter, int len = 4096) {
            SynthEngine engine;
            engine.initialize(kSr);
            auto p = baseParams();
            set(p, pAStartShape, kSquare); set(p, pAEndShape, kSquare);
            set(p, pBStartShape, kSquare); set(p, pBEndShape, kSquare);
            set(p, pBalance, 0.5f);
            set(p, pOutputDrive, drive);
            set(p, pOutputShape, shape);
            set(p, pOutputLimiter, limiter);
            engine.setAllParameters(p);
            Buffers buf(len);
            engine.allNotesOff();
            const int notes[] = {48, 52, 55, 60, 64, 67, 72, 76};
            for (int n = 0; n < 8; ++n) engine.noteOn(notes[n], 1.f, 0.f, n + 1);
            SynthContext ctx{kSr, 120.f};
            engine.render(buf.l.data(), buf.r.data(), len, ctx);
            return buf;
        };

        // Off is bit-identical to the existing output path.
        Buffers offRef = renderHot(0.5f, kOutSoft, 0.0);
        Buffers onBuf = renderHot(0.5f, kOutSoft, 1.0);
        float offPeak = 0.f;
        int clampedSamples = 0;
        for (int i = 0; i < 4096; ++i) {
            offPeak = std::max(offPeak, std::max(std::abs(offRef.l[i]), std::abs(offRef.r[i])));
            if (std::abs(onBuf.l[i]) <= 1.0f + 1e-6f && std::abs(onBuf.r[i]) <= 1.0f + 1e-6f) {
                if (std::abs(onBuf.l[i]) >= 1.0f - 1e-4f || std::abs(onBuf.r[i]) >= 1.0f - 1e-4f) {
                    ++clampedSamples;
                }
            }
        }
        check(offPeak > 1.0f, "limiter off allows a hot driven signal to exceed full scale");
        check(clampedSamples > 0, "limiter on pins hot peaks at full scale");
        float maxAbsOn = 0.f;
        bool finite = true;
        for (int mode = 0; mode < kNumOutputShapes; ++mode) {
            for (float drive : {0.f, 0.33f, 0.75f, 1.f}) {
                Buffers on = renderHot(drive, mode, 1.0, 1024);
                for (int i = 0; i < 1024; ++i) {
                    if (!std::isfinite(on.l[i]) || !std::isfinite(on.r[i])) finite = false;
                    maxAbsOn = std::max(maxAbsOn, std::max(std::abs(on.l[i]), std::abs(on.r[i])));
                }
            }
        }
        Buffers quietOff = renderLimited(0.25f, 0.f, kOutSoft, 0.0, 1024);
        Buffers quietOn = renderLimited(0.25f, 0.f, kOutSoft, 1.0, 1024);
        float quietDiff = 0.f;
        for (int i = 0; i < 1024; ++i) {
            quietDiff = std::max(quietDiff, std::abs(quietOff.l[i] - quietOn.l[i]));
            quietDiff = std::max(quietDiff, std::abs(quietOff.r[i] - quietOn.r[i]));
        }
        check(finite, "limiter produces finite output across all shapes and drives");
        check(quietDiff == 0.f, "limiter leaves sub-unity signals unchanged");
        check(maxAbsOn <= 1.0f + 1e-6f, "limiter on keeps every output sample within [-1, +1]");
    }

    // ------------------------------------------------------------------
    std::printf("\n[19] Custom drawable waveforms per generator\n");
    {
        check(kNumShapes == 7 && kCustom == 6, "shape bank exposes Custom as the 7th shape");
        check(paramInfo(pAStartShape).numSteps == 7 && paramInfo(pAEndShape).numSteps == 7 &&
              paramInfo(pBStartShape).numSteps == 7 && paramInfo(pBEndShape).numSteps == 7,
              "start/end shape params expose the Custom slot");
        check(formatParamValue(pAStartShape, kCustom) == "Custom" &&
              formatParamValue(pBEndShape, kCustom) == "Custom",
              "custom shape formats as Custom");

        WavetableBank b;
        b.initialize(kSr);
        {
            auto defaults = b.acquireCustomTables();
            float maxDiff = 0.f;
            bool allFinite = true;
            for (int gen = 0; gen < 2; ++gen) {
                for (int mip = 0; mip < kNumMips; ++mip) {
                    for (int k = 0; k < 64; ++k) {
                        const float ph = static_cast<float>(k) / 64.f + 0.007f;
                        const float c = b.shapeValue(defaults.get(), gen, kCustom, mip, ph);
                        const float s = b.shapeAt(kSine, mip, ph);
                        if (!std::isfinite(c)) allFinite = false;
                        maxDiff = std::max(maxDiff, std::abs(c - s));
                    }
                }
            }
            check(allFinite, "default custom tables are finite across both generators and all mips");
            check(maxDiff < 1e-4f, "default custom wave equals Sine");
        }

        // Independent per-generator cycles: gen A = 2nd harmonic, gen B stays sine.
        CustomCycle second{};
        for (int i = 0; i < kCustomCycleSize; ++i) {
            second[i] = static_cast<float>(std::sin(2.0 * 6.283185307179586 * i / kCustomCycleSize));
        }
        b.setCustomCycle(0, second);
        {
            auto t = b.acquireCustomTables();
            const float aQuarter = std::abs(b.shapeValue(t.get(), 0, kCustom, 0, 0.25f));
            const float aEighth = b.shapeValue(t.get(), 0, kCustom, 0, 0.125f);
            const float bQuarter = b.shapeValue(t.get(), 1, kCustom, 0, 0.25f);
            check(aEighth > 0.95f && aQuarter < 0.05f,
                  "generator A custom slot follows the drawn 2nd-harmonic cycle");
            check(bQuarter > 0.95f, "generator B custom slot stays on its own default sine");
        }

        auto renderCustom = [&](int startShape, int endShape, float morph, float balance,
                                const CustomCycle* customA, int len = 4096, int note = 69) {
            SynthEngine engine;
            engine.initialize(kSr);
            if (customA) engine.setCustomCycle(0, *customA);
            auto p = baseParams();
            set(p, pAStartShape, startShape); set(p, pAEndShape, endShape);
            set(p, pBStartShape, kCustom); set(p, pBEndShape, kCustom);
            set(p, pBalance, balance);
            set(p, pAMorph, morph);
            engine.setAllParameters(p);
            Buffers buf(len);
            renderNote(engine, buf, note);
            return buf;
        };

        // Engine default Custom A == built-in Sine A.
        Buffers builtinSine = renderCustom(kSine, kSine, 0.f, 1.f, nullptr);
        Buffers defaultCustom = renderCustom(kCustom, kCustom, 0.f, 1.f, nullptr);
        float sineDiff = 0.f;
        for (int i = 0; i < 4096; ++i) {
            sineDiff = std::max(sineDiff, std::abs(builtinSine.l[i] - defaultCustom.l[i]));
        }
        check(sineDiff < 1e-4f, "default Custom renders identically to built-in Sine");

        // Per-generator independence at engine level: A's custom = -sine, B's = +sine.
        CustomCycle negSine = defaultCustomCycle();
        for (float& s : negSine) s = -s;
        Buffers aOnly = renderCustom(kCustom, kCustom, 0.f, 1.f, &negSine);
        Buffers bOnly = renderCustom(kCustom, kCustom, 0.f, 0.f, &negSine);
        float cancelErr = 0.f;
        for (int i = 0; i < 4096; ++i) {
            cancelErr = std::max(cancelErr, std::abs(aOnly.l[i] + bOnly.l[i]));
        }
        check(peak(aOnly.l) > 0.3f && cancelErr < 1e-4f,
              "Gen A and Gen B resolve Custom to their own independent cycles");

        // Morphing between Custom and a built-in shape is a linear per-sample blend.
        Buffers customEnd = renderCustom(kCustom, kCustom, 0.f, 1.f, &second);
        Buffers sawEnd = renderCustom(kSaw, kSaw, 0.f, 1.f, &second);
        Buffers morph0 = renderCustom(kCustom, kSaw, 0.f, 1.f, &second);
        Buffers morph1 = renderCustom(kCustom, kSaw, 1.f, 1.f, &second);
        Buffers morphHalf = renderCustom(kCustom, kSaw, 0.5f, 1.f, &second);
        float end0Err = 0.f;
        float end1Err = 0.f;
        float midErr = 0.f;
        for (int i = 0; i < 4096; ++i) {
            end0Err = std::max(end0Err, std::abs(morph0.l[i] - customEnd.l[i]));
            end1Err = std::max(end1Err, std::abs(morph1.l[i] - sawEnd.l[i]));
            midErr = std::max(midErr, std::abs(morphHalf.l[i] - 0.5f * (customEnd.l[i] + sawEnd.l[i])));
        }
        check(end0Err < 1e-4f && end1Err < 1e-4f && midErr < 1e-4f,
              "Morph blends between Custom and a built-in shape linearly");

        // Drawn saw cycle rebuilt into band-limited mips: no sub-fundamental alias.
        CustomCycle drawnSaw{};
        for (int i = 0; i < kCustomCycleSize; ++i) {
            drawnSaw[i] = 2.f * static_cast<float>(i) / static_cast<float>(kCustomCycleSize) - 1.f;
        }
        Buffers highCustom = renderCustom(kCustom, kCustom, 0.f, 1.f, &drawnSaw, 4096, 100);
        const float f0 = 440.f * std::pow(2.f, (100.f - 69.f) / 12.f);
        std::vector<float> steady(highCustom.l.begin() + 64, highCustom.l.end());
        const double sub = bandPower(steady, kSr, 20.f, 0.45f * f0);
        const double fundamental = bandPower(steady, kSr, 0.8f * f0, 1.2f * f0);
        const double ratio = sub / std::max(1e-12, fundamental);
        std::printf("    custom saw E7 sub-fundamental / fundamental: %.8f\n", ratio);
        check(ratio < 0.001, "custom waveform is band-limited at high notes");
    }

    // ------------------------------------------------------------------
    std::printf("\n[20] YRGN v2 state round-trip and v1 fallback\n");
    {
        check(kStateMagic == 0x5952474E, "state magic is YRGN");
        check(kStateVersion == 2, "state version is 2");
        NormalizedParams in{};
        ParamValues p = baseParams();
        set(p, pOutputLimiter, 1.0);
        set(p, pAStartShape, kCustom);
        set(p, pOutputDrive, 0.42);
        for (ParamID id = 0; id < kNumParams; ++id) in[id] = p.normalized(id);
        CustomCycle customA = defaultCustomCycle();
        CustomCycle customB{};
        for (int i = 0; i < kCustomCycleSize; ++i) {
            customA[i] = static_cast<float>(0.5 * std::sin(6.283185307179586 * i / kCustomCycleSize) +
                                            0.25 * std::sin(2.0 * 6.283185307179586 * i / kCustomCycleSize));
            customB[i] = -customA[i];
        }

        MemoryStream out;
        check(writeParamState(&out, in, customA, customB) == Steinberg::kResultTrue,
              "writeParamState succeeds into memory stream");
        out.seek(0, MemoryStream::kIBSeekSet);

        NormalizedParams loaded{};
        CustomCycle loadedA{};
        CustomCycle loadedB{};
        check(readParamState(&out, loaded, loadedA, loadedB) == Steinberg::kResultTrue,
              "readParamState succeeds for v2 state");
        double maxParamErr = 0.0;
        for (ParamID id = 0; id < kNumParams; ++id) {
            maxParamErr = std::max(maxParamErr, std::abs(loaded[id] - in[id]));
        }
        float maxWaveErr = 0.f;
        for (int i = 0; i < kCustomCycleSize; ++i) {
            maxWaveErr = std::max(maxWaveErr, std::abs(loadedA[i] - customA[i]));
            maxWaveErr = std::max(maxWaveErr, std::abs(loadedB[i] - customB[i]));
        }
        check(maxParamErr < 1e-6, "v2 state restores all parameter values");
        check(maxWaveErr < 1e-7f, "v2 state restores both drawn custom cycles");

        // A legacy v1 state (54 params, no custom blob) loads with defaults.
        MemoryStream v1;
        auto writeRaw = [&](const void* data, size_t bytes) {
            v1.write(const_cast<void*>(data), static_cast<Steinberg::int32>(bytes), nullptr);
        };
        const int32_t magic = kStateMagic;
        const int32_t version = 1;
        const int32_t oldCount = 54;
        writeRaw(&magic, sizeof(magic));
        writeRaw(&version, sizeof(version));
        writeRaw(&oldCount, sizeof(oldCount));
        ParamValues legacy = baseParams();
        set(legacy, pMasterVolume, 0.33);
        for (int i = 0; i < oldCount; ++i) {
            const float v = static_cast<float>(legacy.normalized(static_cast<ParamID>(i)));
            writeRaw(&v, sizeof(v));
        }
        v1.seek(0, MemoryStream::kIBSeekSet);
        NormalizedParams legacyOut{};
        CustomCycle legacyA{};
        CustomCycle legacyB{};
        check(readParamState(&v1, legacyOut, legacyA, legacyB) == Steinberg::kResultTrue,
              "v1 state still loads");
        const CustomCycle sine = defaultCustomCycle();
        float legacySineErr = 0.f;
        for (int i = 0; i < kCustomCycleSize; ++i) {
            legacySineErr = std::max(legacySineErr, std::abs(legacyA[i] - sine[i]));
            legacySineErr = std::max(legacySineErr, std::abs(legacyB[i] - sine[i]));
        }
        check(std::abs(legacyOut[pMasterVolume] - legacy.normalized(pMasterVolume)) < 1e-6 &&
              legacyOut[pOutputLimiter] == defaultNormalizedParams()[pOutputLimiter],
              "v1 state keeps old params and defaults the new limiter to Off");
        check(legacySineErr < 1e-6f, "v1 state defaults both custom cycles to Sine");
    }

    std::printf("\n%s (%d failures)\n", gFailures ? "TESTS FAILED" : "ALL TESTS PASSED", gFailures);
    return gFailures ? 1 : 0;
}
