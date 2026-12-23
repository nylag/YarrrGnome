#pragma once

#include "parameters.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <memory>

namespace yarrrgnome {

constexpr int kTableSize = 2048;
constexpr int kTableMask = kTableSize - 1;
constexpr int kNumMips = 10;
constexpr int kBaseHarmonics = 256;
constexpr float kNyquistGuard = 0.45f;

// Band-limited tables for the two user-drawn custom cycles
// (gen 0 = Generator A, gen 1 = Generator B).
struct CustomTables {
    std::array<std::array<std::array<float, kTableSize>, kNumMips>, 2> gen{};
};

// Band-limited shape wavetables (6 built-in shapes x octave-spaced harmonic
// budgets) plus one drawable custom cycle per generator, rebuilt from the
// drawn samples into the same band-limited mip layout.
// All built-in shapes start at zero crossing (phase 0 -> value 0, rising) so
// that a generator's Start Phase knob directly means "where in the cycle it
// begins".
class WavetableBank {
public:
    void initialize(float sampleRate);
    float getSampleRate() const { return sampleRate_; }
    bool isReady() const { return ready_; }

    // Linear-interpolated read of one built-in shape at one mip level. Phase wraps.
    float shapeAt(int shape, int mip, float phase) const;

    // Rebuild the band-limited mip tables for generator `gen` (0 = A, 1 = B)
    // from a drawn single-cycle waveform. Safe to call while audio is rendering;
    // readers acquire an immutable snapshot via acquireCustomTables().
    void setCustomCycle(int gen, const CustomCycle& cycle);
    std::shared_ptr<const CustomTables> acquireCustomTables() const;

    // Resolve any shape for a generator: built-in shapes read the built-in
    // tables, kCustom reads that generator's custom tables.
    float shapeValue(const CustomTables* custom, int gen, int shape, int mip, float phase) const;

    // Returns the two adjacent mip levels (both guaranteed alias-free at freq)
    // and their crossfade weight.
    void mipForFrequency(float freq, int& m1, int& m2, float& blend) const;

    // Composite waveform used by the GUI scope (no voice state involved).
    // `custom` may be null, in which case the current snapshot is acquired.
    float compositeAt(float phase, int aStart, int aEnd, float morphA, float aPhase,
                      int bStart, int bEnd, float morphB, float bPhase,
                      float balance, int mip, const CustomTables* custom = nullptr) const;

private:
    static double harmonicAmplitude(int shape, int n);
    void buildShape(int shape);
    static void buildCustomGenerator(CustomTables& out, int gen, const CustomCycle& cycle);

    using TableData = std::array<std::array<std::array<float, kTableSize>, kNumMips>, kNumBuiltinShapes>;
    std::unique_ptr<TableData> tables_;
    std::shared_ptr<const CustomTables> custom_;
    float sampleRate_ = 48000.f;
    bool ready_ = false;
};

inline float readTable(const float* table, float phase) {
    phase = phase - std::floor(phase);
    float pos = phase * static_cast<float>(kTableSize);
    int i0 = static_cast<int>(pos) & kTableMask;
    int i1 = (i0 + 1) & kTableMask;
    float frac = pos - std::floor(pos);
    return table[i0] + (table[i1] - table[i0]) * frac;
}

} // namespace yarrrgnome
