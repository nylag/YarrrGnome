#include "wavetables.h"

#include <atomic>
#include <cstring>

namespace yarrrgnome {

namespace {
constexpr double kPi = 3.14159265358979323846;
} // namespace

double WavetableBank::harmonicAmplitude(int shape, int n) {
    switch (shape) {
        case kSine:
            return n == 1 ? 1.0 : 0.0;
        case kTriangle:
            if ((n & 1) == 0) return 0.0;
            return (8.0 / (kPi * kPi)) * ((((n - 1) / 2) & 1) ? -1.0 : 1.0) / (static_cast<double>(n) * n);
        case kSaw:
            return (2.0 / kPi) * ((n & 1) ? 1.0 : -1.0) / static_cast<double>(n);
        case kSquare:
            if ((n & 1) == 0) return 0.0;
            return (4.0 / kPi) / static_cast<double>(n);
        case kRevSaw:
            // Same band-limited saw spectrum, opposite ramp direction.
            return -(2.0 / kPi) * ((n & 1) ? 1.0 : -1.0) / static_cast<double>(n);
        case kSuperSaw: {
            // Static stacked-saw table: a comb-shaped saw spectrum formed by
            // seven saw voices with fixed phase offsets, with a gentle high
            // harmonic lift for the bright supersaw character.
            static const double phases[7] = {0.0, 0.71, 1.39, 2.17, 2.83, 3.71, 4.53};
            static const double amps[7] = {1.0, 0.9, 0.9, 0.8, 0.8, 0.7, 0.7};
            double re = 0.0, im = 0.0, total = 0.0;
            for (int v = 0; v < 7; ++v) {
                re += amps[v] * std::cos(phases[v] * n);
                im += amps[v] * std::sin(phases[v] * n);
                total += amps[v];
            }
            const double comb = std::sqrt(re * re + im * im) / total;
            const double saw = (2.0 / kPi) / static_cast<double>(n);
            const double lift = 1.0 + 0.45 * std::log(1.0 + n) / std::log(257.0);
            return saw * (0.55 + 0.45 * comb) * lift;
        }
        default:
            return 0.0;
    }
}

void WavetableBank::buildShape(int shape) {
    // Use the peak of the fullest mip to normalize every mip of this shape consistently.
    double normScale = 1.0;
    for (int mip = 0; mip < kNumMips; ++mip) {
        auto& table = (*tables_)[shape][mip];
        std::memset(table.data(), 0, sizeof(float) * kTableSize);

        int harmonics = std::max(1, kBaseHarmonics >> mip);
        int taperStart = static_cast<int>(harmonics * 0.8);
        double taperWidth = static_cast<double>(harmonics - taperStart);

        for (int n = 1; n <= harmonics; ++n) {
            double amp = harmonicAmplitude(shape, n);
            if (amp == 0.0) continue;
            if (harmonics > 4 && n > taperStart && taperWidth > 0.0) {
                double u = (n - taperStart) / taperWidth;
                amp *= 0.5 * (1.0 + std::cos(kPi * u));
            }

            // Accumulate amp * sin(n * 2*pi*k / kTableSize) with a rotating phasor.
            double step = 2.0 * kPi * n / static_cast<double>(kTableSize);
            double wr = std::cos(step);
            double wi = std::sin(step);
            double r = 1.0;
            double im = 0.0;
            for (int k = 0; k < kTableSize; ++k) {
                table[k] += static_cast<float>(amp * im);
                double nextR = r * wr - im * wi;
                im = r * wi + im * wr;
                r = nextR;
            }
        }

        if (mip == 0) {
            double peak = 0.0;
            for (float s : table) peak = std::max(peak, std::abs(static_cast<double>(s)));
            if (peak > 1e-9) normScale = 1.0 / peak;
        }
        if (normScale != 1.0) {
            for (float& s : table) s = static_cast<float>(s * normScale);
        }
    }
}

void WavetableBank::buildCustomGenerator(CustomTables& out, int gen, const CustomCycle& cycle) {
    gen = std::clamp(gen, 0, 1);
    constexpr int N = kCustomCycleSize;
    constexpr int maxH = N / 2 - 1; // Nyquist bin omitted (255 harmonics max)

    // Real Fourier coefficients of the drawn single cycle. DC (n = 0) is
    // intentionally omitted so a custom wave never introduces a DC offset.
    std::array<double, N / 2> a{};
    std::array<double, N / 2> b{};
    for (int n = 1; n <= maxH; ++n) {
        double sa = 0.0;
        double sb = 0.0;
        const double wStep = 2.0 * kPi * static_cast<double>(n) / static_cast<double>(N);
        for (int k = 0; k < N; ++k) {
            const double s = static_cast<double>(cycle[k]);
            const double w = wStep * static_cast<double>(k);
            sa += s * std::cos(w);
            sb += s * std::sin(w);
        }
        a[n] = 2.0 * sa / static_cast<double>(N);
        b[n] = 2.0 * sb / static_cast<double>(N);
    }

    // Same harmonic budget / cosine taper as the built-in shapes so custom
    // cycles are band-limited and alias-free across all mip levels.
    for (int mip = 0; mip < kNumMips; ++mip) {
        auto& table = out.gen[gen][mip];
        table.fill(0.f);

        const int harmonics = std::max(1, kBaseHarmonics >> mip);
        const int taperStart = static_cast<int>(harmonics * 0.8);
        const double taperWidth = static_cast<double>(harmonics - taperStart);
        const int limit = std::min(harmonics, maxH);

        for (int n = 1; n <= limit; ++n) {
            double ca = a[n];
            double cb = b[n];
            if (harmonics > 4 && n > taperStart && taperWidth > 0.0) {
                const double u = static_cast<double>(n - taperStart) / taperWidth;
                const double taper = 0.5 * (1.0 + std::cos(kPi * u));
                ca *= taper;
                cb *= taper;
            }
            if (std::abs(ca) < 1e-12 && std::abs(cb) < 1e-12) continue;

            // Accumulate ca*cos(n*theta) + cb*sin(n*theta) with a rotating phasor.
            const double step = 2.0 * kPi * static_cast<double>(n) / static_cast<double>(kTableSize);
            const double wr = std::cos(step);
            const double wi = std::sin(step);
            double r = 1.0;
            double im = 0.0;
            for (int k = 0; k < kTableSize; ++k) {
                table[k] += static_cast<float>(ca * r + cb * im);
                const double nextR = r * wr - im * wi;
                im = r * wi + im * wr;
                r = nextR;
            }
        }
    }
}

void WavetableBank::initialize(float sampleRate) {
    if (!tables_) tables_ = std::make_unique<TableData>();
    sampleRate_ = std::clamp(sampleRate, 8000.f, 384000.f);
    for (int shape = 0; shape < kNumBuiltinShapes; ++shape) {
        buildShape(shape);
    }
    if (!std::atomic_load_explicit(&custom_, std::memory_order_acquire)) {
        auto defaults = std::make_shared<CustomTables>();
        const CustomCycle sine = defaultCustomCycle();
        buildCustomGenerator(*defaults, 0, sine);
        buildCustomGenerator(*defaults, 1, sine);
        std::shared_ptr<const CustomTables> stored = defaults;
        std::atomic_store_explicit(&custom_, stored, std::memory_order_release);
    }
    ready_ = true;
}

void WavetableBank::setCustomCycle(int gen, const CustomCycle& cycle) {
    gen = std::clamp(gen, 0, 1);
    CustomCycle cleaned = cycle;
    for (float& s : cleaned) {
        s = std::isfinite(s) ? std::clamp(s, -1.f, 1.f) : 0.f;
    }
    auto next = std::make_shared<CustomTables>();
    const auto base = std::atomic_load_explicit(&custom_, std::memory_order_acquire);
    if (base) {
        *next = *base;
    } else {
        // Make sure the other generator starts from the default sine cycle even
        // if a custom cycle is set before initialize() is called.
        const CustomCycle sine = defaultCustomCycle();
        buildCustomGenerator(*next, 0, sine);
        buildCustomGenerator(*next, 1, sine);
    }
    buildCustomGenerator(*next, gen, cleaned);
    std::shared_ptr<const CustomTables> stored = next;
    std::atomic_store_explicit(&custom_, stored, std::memory_order_release);
}

std::shared_ptr<const CustomTables> WavetableBank::acquireCustomTables() const {
    return std::atomic_load_explicit(&custom_, std::memory_order_acquire);
}

void WavetableBank::mipForFrequency(float freq, int& m1, int& m2, float& blend) const {
    float fBase = (kNyquistGuard * sampleRate_) / static_cast<float>(kBaseHarmonics);
    float t = std::log2(std::max(freq, 1.f) / fBase);

    if (t <= -1.f) {
        m1 = 0;
        m2 = 0;
        blend = 0.f;
        return;
    }
    int j = static_cast<int>(std::floor(t));
    int low = std::clamp(j + 1, 0, kNumMips - 1);
    int high = std::clamp(j + 2, 0, kNumMips - 1);
    m1 = low;
    m2 = high;
    blend = std::clamp(t - static_cast<float>(j), 0.f, 1.f);
}

float WavetableBank::shapeAt(int shape, int mip, float phase) const {
    if (!tables_) return 0.f;
    shape = std::clamp(shape, 0, kNumBuiltinShapes - 1);
    return readTable((*tables_)[shape][std::clamp(mip, 0, kNumMips - 1)].data(), phase);
}

float WavetableBank::shapeValue(const CustomTables* custom, int gen, int shape, int mip, float phase) const {
    if (shape == kCustom) {
        if (!custom) return 0.f;
        gen = std::clamp(gen, 0, 1);
        return readTable(custom->gen[gen][std::clamp(mip, 0, kNumMips - 1)].data(), phase);
    }
    return shapeAt(shape, mip, phase);
}

float WavetableBank::compositeAt(float phase, int aStart, int aEnd, float morphA, float aPhase,
                                 int bStart, int bEnd, float morphB, float bPhase,
                                 float balance, int mip, const CustomTables* custom) const {
    std::shared_ptr<const CustomTables> held;
    if (!custom) {
        held = acquireCustomTables();
        custom = held.get();
    }
    const float pa = phase + aPhase;
    const float pb = phase + bPhase;
    const float a0 = shapeValue(custom, 0, aStart, mip, pa);
    const float a1 = shapeValue(custom, 0, aEnd, mip, pa);
    const float b0 = shapeValue(custom, 1, bStart, mip, pb);
    const float b1 = shapeValue(custom, 1, bEnd, mip, pb);
    const float a = a0 + (a1 - a0) * morphA;
    const float b = b0 + (b1 - b0) * morphB;
    return balance * a + (1.f - balance) * b;
}

} // namespace yarrrgnome
