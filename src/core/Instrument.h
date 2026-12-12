// Instruments: what each pixel row "plays".
//
//   WaveSynth    - single-cycle wavetable oscillator per row
//   GrainSynth   - a grain window multiplied with the wavetable, retriggered every
//                  period; Formant sets the wavetable's frequency inside the grain,
//                  Bandwidth sets the grain length (short grain = rich, wide band)
//   MultiWave    - three oscillators combined by a mode (parallel, FM, phase
//                  distortion, waveshaper, pulse width, fuzzy, A+B attack / C sustain)
//   Sampler      - one sample, pitched so that its Base Pitch plays at the row's frequency
//   MultiSampler - up to 32 samples mapped to note ranges
//
// Common to all: Gain (100% = 0 dB), Attack and Release (ms) applied when a row's
// note starts (pixel turns on) and ends (pixel turns off).
#pragma once
#include "Wavetable.h"
#include <memory>
#include <string>
#include <vector>
#include <array>

namespace ps {

enum class InstrumentType { WaveSynth = 0, GrainSynth, MultiWave, Sampler, MultiSampler, NumTypes };
enum class GrainShape { Hanning = 0, Sine, Cubic, Triangle, Unbalanced, NumShapes };
enum class MultiWaveMode { Parallel = 0, FM, FMChain, PhaseDistortion, WaveShaper, PulseWidth, Fuzzy, ABAttackCSustain, NumModes };
enum class LoopMode { None = 0, Normal, Crossfaded, Natural, NumModes };

const char* instrumentTypeName (InstrumentType t);
const char* grainShapeName (GrainShape s);
const char* multiWaveModeName (MultiWaveMode m);
const char* loopModeName (LoopMode m);

struct SampleData
{
    std::string name;
    double sampleRate = 44100.0;
    std::vector<float> left, right;     // right empty = mono
    int loopStart = -1, loopEnd = -1;    // embedded loop points (Natural loop), -1 = none
    bool isStereo() const { return ! right.empty(); }
    int length() const { return (int) left.size(); }
};

struct SampleZone
{
    std::shared_ptr<const SampleData> sample;
    int rootNote = 60;                   // MIDI note at which the sample plays unchanged (C3 = 60)
    int lowNote = 0, highNote = 127;     // MultiSampler key range (inclusive)
};

struct Oscillator
{
    std::shared_ptr<const Wavetable> table;
    int wavePreset = 0;                  // index of Wavetable::Preset, -1 = custom
    float level = 1.0f;
    float ratio = 1.0f;                  // pitch ratio (shown as %, 100% = same pitch, 50% = octave down)
    float detuneCents = 0.0f;
};

struct Instrument
{
    InstrumentType type = InstrumentType::WaveSynth;

    // common
    float gain = 1.0f;
    float attackMs = 0.0f, releaseMs = 0.0f;

    // WaveSynth / GrainSynth wavetable
    std::shared_ptr<const Wavetable> table = std::make_shared<Wavetable>();
    int wavePreset = 0;

    // GrainSynth
    GrainShape grainShape = GrainShape::Hanning;
    float formant = 2.0f;                // wavetable frequency / note frequency
    float bandwidth = 0.5f;              // grain length as a fraction of the period (0.02..1)
    float sweepOctaves = 0.0f;           // formant starts this many octaves away and settles
    float sweepMs = 200.0f;

    // MultiWave
    MultiWaveMode mwMode = MultiWaveMode::Parallel;
    std::array<Oscillator, 3> osc;
    float modAmount = 0.3f;              // FM index / PD amount / drive / pulse width / fuzz (0..1)
    float abAttackMs = 150.0f;

    // Sampler (zones[0]) and MultiSampler (all zones)
    std::vector<SampleZone> zones;
    LoopMode loopMode = LoopMode::None;
    float crossfadeMs = 50.0f;

    Instrument();
    static constexpr int maxZones = 32;

    // MultiSampler helpers
    int zoneForNote (int midiNote) const;          // -1 if none
    void autoRanges();                              // split the keyboard between zones by root note
    static int noteFromName (const std::string& fileName);  // "Piano C#3.wav" -> 61, -1 if none
};

} // namespace ps
