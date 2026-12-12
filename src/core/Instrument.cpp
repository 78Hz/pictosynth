#include "Instrument.h"
#include <algorithm>
#include <cctype>

namespace ps {

const char* instrumentTypeName (InstrumentType t)
{
    switch (t)
    {
        case InstrumentType::WaveSynth: return "WaveSynth";
        case InstrumentType::GrainSynth: return "GrainSynth";
        case InstrumentType::MultiWave: return "MultiWave";
        case InstrumentType::Sampler: return "Sampler";
        case InstrumentType::MultiSampler: return "MultiSampler";
        default: return "?";
    }
}

const char* grainShapeName (GrainShape s)
{
    switch (s)
    {
        case GrainShape::Hanning: return "Hanning";
        case GrainShape::Sine: return "Sine";
        case GrainShape::Cubic: return "Cubic";
        case GrainShape::Triangle: return "Triangle";
        case GrainShape::Unbalanced: return "Unbalanced (fast attack)";
        default: return "?";
    }
}

const char* multiWaveModeName (MultiWaveMode m)
{
    switch (m)
    {
        case MultiWaveMode::Parallel: return "Parallel (A + B + C)";
        case MultiWaveMode::FM: return "FM (A modulates B) + C";
        case MultiWaveMode::FMChain: return "FM chain (A > B > C)";
        case MultiWaveMode::PhaseDistortion: return "Phase distortion (A) + B + C";
        case MultiWaveMode::WaveShaper: return "WaveShaper (A + B) + C";
        case MultiWaveMode::PulseWidth: return "Pulse width (A) + B + C";
        case MultiWaveMode::Fuzzy: return "Fuzzy";
        case MultiWaveMode::ABAttackCSustain: return "AB attack, C sustain";
        default: return "?";
    }
}

const char* loopModeName (LoopMode m)
{
    switch (m)
    {
        case LoopMode::None: return "No loop (one shot)";
        case LoopMode::Normal: return "Loop";
        case LoopMode::Crossfaded: return "Crossfaded loop";
        case LoopMode::Natural: return "Natural loop (file loop points)";
        default: return "?";
    }
}

Instrument::Instrument()
{
    const Wavetable::Preset p[3] = { Wavetable::Preset::Sine, Wavetable::Preset::Saw, Wavetable::Preset::Triangle };
    const float ratios[3] = { 1.0f, 2.0f, 1.0f };
    const float levels[3] = { 1.0f, 0.5f, 0.0f };
    for (int i = 0; i < 3; ++i)
    {
        osc[(size_t) i].wavePreset = (int) p[i];
        osc[(size_t) i].table = std::make_shared<Wavetable> (Wavetable::preset (p[i]));
        osc[(size_t) i].ratio = ratios[i];
        osc[(size_t) i].level = levels[i];
    }
}

int Instrument::zoneForNote (int note) const
{
    if (zones.empty()) return -1;
    if (type == InstrumentType::Sampler) return 0;
    for (size_t i = 0; i < zones.size(); ++i)
        if (zones[i].sample && note >= zones[i].lowNote && note <= zones[i].highNote) return (int) i;
    // outside every range: nearest root
    int best = -1, bestDist = 1 << 30;
    for (size_t i = 0; i < zones.size(); ++i)
        if (zones[i].sample && std::abs (zones[i].rootNote - note) < bestDist) { bestDist = std::abs (zones[i].rootNote - note); best = (int) i; }
    return best;
}

void Instrument::autoRanges()
{
    if (zones.empty()) return;
    std::stable_sort (zones.begin(), zones.end(), [] (const SampleZone& a, const SampleZone& b) { return a.rootNote < b.rootNote; });
    for (size_t i = 0; i < zones.size(); ++i)
    {
        zones[i].lowNote = i == 0 ? 0 : (zones[i - 1].rootNote + zones[i].rootNote) / 2 + 1;
        zones[i].highNote = i + 1 == zones.size() ? 127 : (zones[i].rootNote + zones[i + 1].rootNote) / 2;
    }
}

int Instrument::noteFromName (const std::string& fileName)
{
    // strip extension and the .L / .R suffix of split stereo files
    std::string s = fileName;
    if (auto dot = s.find_last_of ('.'); dot != std::string::npos) s = s.substr (0, dot);
    if (s.size() > 2 && s[s.size() - 2] == '.' && (s.back() == 'L' || s.back() == 'R')) s = s.substr (0, s.size() - 2);
    // scan from the end for <letter>[#|b]<octave>, octave may be negative (C-2 .. G8)
    static const int pcs[7] = { 9, 11, 0, 2, 4, 5, 7 };   // A B C D E F G
    for (int i = (int) s.size() - 1; i >= 0; --i)
    {
        char c = (char) std::toupper ((unsigned char) s[(size_t) i]);
        if (c < 'A' || c > 'G') continue;
        if (i > 0 && std::isalpha ((unsigned char) s[(size_t) i - 1])) continue;   // must start a token
        size_t j = (size_t) i + 1;
        int pc = pcs[c - 'A'];
        if (j < s.size() && (s[j] == '#' || s[j] == 's')) { ++pc; ++j; }
        else if (j < s.size() && s[j] == 'b') { --pc; ++j; }
        bool neg = false;
        if (j < s.size() && s[j] == '-') { neg = true; ++j; }
        if (j >= s.size() || ! std::isdigit ((unsigned char) s[j])) continue;
        int oct = s[j] - '0';
        if (j + 1 < s.size() && std::isdigit ((unsigned char) s[j + 1])) continue;   // not a single-digit octave
        if (neg) oct = -oct;
        int note = (oct + 2) * 12 + pc;    // C3 = 60
        if (note >= 0 && note <= 127) return note;
    }
    return -1;
}

} // namespace ps
