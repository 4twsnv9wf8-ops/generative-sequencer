// genseq — modulation sources, parameters and macros. See modulation.hpp.
#include "genseq/modulation.hpp"
#include "genseq/random.hpp"
#include "genseq/util.hpp"

namespace genseq {

namespace {
constexpr const char* kMacroNames[kMacroCount] = {"memory", "density", "complexity", "evolution", "tension", "space", "motion", "phraseLength", "resolution"};
constexpr ParamDesc kParams[] = {
    {ParamId::Density, "density", 0, 2000, ApplyAt::Step, false},
    {ParamId::Velocity, "velocity", -64, 64, ApplyAt::Step, false},
    {ParamId::Gate, "gate", 100, 2000, ApplyAt::Step, false},
    {ParamId::Swing, "swing", 500, 750, ApplyAt::Step, false},
    {ParamId::Humanize, "humanize", 0, 2000, ApplyAt::Step, false},
    {ParamId::RatchetProb, "ratchet", 0, 1000, ApplyAt::Step, false},
    {ParamId::MutationProb, "mutation", 0, 1000, ApplyAt::Step, false},
    {ParamId::TuringKnob, "turingKnob", -1000, 1000, ApplyAt::Step, false},
    {ParamId::EuclidPulses, "pulses", 0, 32, ApplyAt::Pattern, false},
    {ParamId::Octave, "octave", -3, 3, ApplyAt::Bar, false},
    {ParamId::CpStrictness, "strictness", 0, 3, ApplyAt::Bar, false},
    {ParamId::CpChoice, "choice", 0, 1000, ApplyAt::Step, false},
    {ParamId::HarmonyTension, "harmonyTension", 0, 1000, ApplyAt::Chord, true},
    {ParamId::HarmonyRate, "harmonyRate", -1000, 1000, ApplyAt::Chord, true},
    {ParamId::DelayAware, "delayAware", 0, 1000, ApplyAt::Step, false},
    {ParamId::EchoFeedback, "echoFeedback", 0, 950, ApplyAt::Step, false},
    {ParamId::Gravity, "gravity", 0, 1000, ApplyAt::Step, false},
    {ParamId::HarmonyGravity, "harmonyGravity", 0, 1000, ApplyAt::Chord, true},
    {ParamId::Chromaticism, "chromaticism", 0, 1000, ApplyAt::Step, false},
    {ParamId::Development, "development", 0, 1000, ApplyAt::Pattern, false},
    {ParamId::Silence, "silence", 0, 3000, ApplyAt::Pattern, false},
    {ParamId::OrnamentRate, "ornamentRate", 0, 1000, ApplyAt::Step, false},
    {ParamId::OrnamentResolution, "ornamentResolution", -4, 4, ApplyAt::Step, false},
    {ParamId::MelodicResolution, "melodicResolution", 0, 1000, ApplyAt::Step, false},
    {ParamId::PhraseLength, "phraseLength", -1000, 1000, ApplyAt::Pattern, false},
    {ParamId::ChordTension, "chordTension", 0, 1000, ApplyAt::Step, false},
    {ParamId::HarmonicResolution, "harmonicResolution", 0, 1000, ApplyAt::Chord, true},
};
static_assert(sizeof(kParams) / sizeof(kParams[0]) == static_cast<std::size_t>(ParamId::Count));

int64_t floorDiv64(int64_t a, int64_t b) { return a / b - ((a % b != 0) && ((a < 0) != (b < 0))); }
int randomAt(uint64_t seed, uint64_t stream, int64_t k) {
    Rng r(seed, stream);
    r.setCounter(static_cast<uint64_t>(k));
    return r.range(-1000, 1000);
}
} // namespace

const char* macroName(int k) { return k >= 0 && k < kMacroCount ? kMacroNames[k] : "?"; }
int macroIndex(std::string_view name) {
    for (int k = 0; k < kMacroCount; ++k) if (name == kMacroNames[k]) return k;
    return -1;
}

const ParamDesc& paramDesc(ParamId p) { return kParams[static_cast<std::size_t>(p)]; }
bool parseParam(std::string_view name, ParamId& out) {
    for (const auto& d : kParams) if (name == d.name) { out = d.id; return true; }
    return false;
}

std::vector<MacroTarget> macroDefaults(int k) {
    switch (static_cast<Macro>(k)) {
        case Macro::Memory: return {{ParamId::MutationProb, -500}, {ParamId::TuringKnob, 500}};
        case Macro::Density: return {{ParamId::Density, 400}, {ParamId::EuclidPulses, 125}};
        case Macro::Complexity: return {{ParamId::RatchetProb, 300}, {ParamId::CpChoice, 500}};
        case Macro::Evolution: return {{ParamId::MutationProb, 500}, {ParamId::HarmonyRate, 500}, {ParamId::Development, 500}};
        case Macro::Tension: return {{ParamId::HarmonyTension, 1000}, {ParamId::Velocity, 150}, {ParamId::ChordTension, 500}};
        case Macro::Space: return {{ParamId::Gate, -300}, {ParamId::Density, -300}, {ParamId::DelayAware, 500}, {ParamId::EchoFeedback, 300}, {ParamId::Silence, 300}};
        case Macro::Motion: return {{ParamId::Humanize, 500}, {ParamId::Swing, 400}, {ParamId::OrnamentRate, 300}};
        case Macro::PhraseLength: return {{ParamId::PhraseLength, 500}};
        // Resolution: its three parts together. Each has its own live value and route target.
        case Macro::Resolution: return {{ParamId::MelodicResolution, 800}, {ParamId::HarmonicResolution, 600}, {ParamId::OrnamentResolution, -500}};
    }
    return {};
}

int fixedSine(int64_t phase16) {
    int64_t p = phase16 & 65535;
    const int sign = p < 32768 ? 1 : -1;
    if (p >= 32768) p -= 32768;
    // Bhaskara I: sin(πu) ≈ 16u(1−u) / (5 − 4u(1−u)), u = p / 32768
    const int64_t a = p * (32768 - p);
    const int64_t num = 16 * a, den = 5LL * 32768 * 32768 - 4 * a;
    return sign * static_cast<int>((num * 1000 + den / 2) / den);
}

int modSourceValue(const ModSource& s, MusicalTime t, uint64_t seed, MusicalTime lastTrigger) {
    if (s.shape == ModShape::Envelope) {
        MusicalTime from = lastTrigger;
        if (s.trigger == EnvTrigger::Period && s.period > 0) from = floorDiv64(t - s.phase, s.period) * s.period + s.phase;
        if (from < 0 || t < from) return 0;
        const MusicalTime d = t - from;
        if (d < s.attack) return static_cast<int>(1000 * d / s.attack);
        if (d < s.attack + s.hold) return 1000;
        if (s.decay > 0 && d < s.attack + s.hold + s.decay) return static_cast<int>(1000 - 1000 * (d - s.attack - s.hold) / s.decay);
        return 0;
    }
    if (s.period <= 0) return 0;
    const MusicalTime x = t + s.phase;
    const int64_t k = floorDiv64(x, s.period);
    const MusicalTime r = x - k * s.period;                       // 0 … period
    const int64_t ph = r * 65536 / s.period;                      // phase in 1/65536 of a turn
    switch (s.shape) {
        case ModShape::Sine: return fixedSine(ph);
        case ModShape::Triangle: return static_cast<int>(ph < 32768 ? -1000 + ph * 2000 / 32768 : 1000 - (ph - 32768) * 2000 / 32768);
        case ModShape::RampUp: return static_cast<int>(-1000 + ph * 2000 / 65536);
        case ModShape::RampDown: return static_cast<int>(1000 - ph * 2000 / 65536);
        case ModShape::Square: return ph < 32768 ? 1000 : -1000;
        case ModShape::Stepped: return randomAt(seed, s.stream, k);
        case ModShape::Smooth: {
            const int a = randomAt(seed, s.stream, k), b = randomAt(seed, s.stream, k + 1);
            const int64_t u = ph, sm = u * u * (3 * 65536 - 2 * u) / (65536LL * 65536);   // smoothstep, 0 … 65536
            return static_cast<int>(a + (b - a) * sm / 65536);
        }
        case ModShape::Drawn: {
            const int n = s.drawnCount;
            if (n == 0) return 0;
            if (n == 1) return s.drawnValue[0];
            // the segment holding ph: from point i to point i+1, the last joined round to the first
            int i = n - 1;
            for (int k = 0; k < n; ++k) { if (s.drawnAt[static_cast<std::size_t>(k)] > ph) break; i = k; }
            const int j = (i + 1) % n;
            int64_t a = s.drawnAt[static_cast<std::size_t>(i)], b = s.drawnAt[static_cast<std::size_t>(j)], x = ph;
            if (j <= i) { b += 65536; if (x < a) x += 65536; }     // wrapping past the end of the period
            const int va = s.drawnValue[static_cast<std::size_t>(i)], vb = s.drawnValue[static_cast<std::size_t>(j)];
            if (b == a) return va;
            return static_cast<int>(va + (vb - va) * (x - a) / (b - a));
        }
        case ModShape::Envelope: break;
    }
    return 0;
}

int macroModValue(const MacroMod& m, int k, MusicalTime t, uint64_t seed) {
    if (!m.active() || m.shape == ModShape::Envelope) return 0;
    ModSource s;
    s.shape = m.shape;
    s.period = m.period;
    s.stream = 0x6d6163726f6d6f64ULL + static_cast<uint64_t>(k);   // "macromod" + k: its own random values
    return static_cast<int>(static_cast<int64_t>(modSourceValue(s, t, seed, -1)) * m.depthPermille / 2000);
}

} // namespace genseq
