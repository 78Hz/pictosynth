// The image-to-sound engine: one oscillator per pixel row.
// x = time (one column lasts `spp` samples at 44.1 kHz), row = pitch,
// red = left amplitude, green = right amplitude (linear 0..1).
#pragma once
#include "Wavetable.h"
#include "Instrument.h"
#include "Canvas.h"
#include "Tuning.h"
#include <memory>
#include <vector>
#include <random>
#include <cmath>
#include <algorithm>

namespace ps {

// Tempo/Duration relationships. SPP always refers to 44.1 kHz, so a picture
// lasts the same time whatever the playback sample rate.
struct TimeBase
{
    double spp = 689.0625;      // samples per pixel @44.1 kHz (120 BPM at 32 px/beat)
    int pixelsPerBeat = 32;
    int beatsPerMeasure = 4;

    double bpm() const { return 60.0 * 44100.0 / (spp * pixelsPerBeat); }
    void setBpm (double b) { spp = 60.0 * 44100.0 / (std::max (1.0, b) * pixelsPerBeat); }
    double secondsForWidth (int w) const { return w * spp / 44100.0; }
    void setDuration (double seconds, int w) { spp = std::max (1.0, seconds * 44100.0 / std::max (1, w)); }
};

enum class PhaseMode { None = 0, SmallMono, LargeMono, SmallStereo, LargeStereo };

// Immutable snapshot of everything the audio thread needs.
struct Score
{
    int w = 0, h = 0;
    std::vector<float> ampL, ampR;   // column-major: [x * h + row]
    std::vector<double> freqs;       // per row
    std::vector<float> rowGain;      // "Amplitude Map": gain per row (1 = unchanged)
    std::shared_ptr<const Instrument> instrument;
    std::shared_ptr<const Wavetable> table;   // = instrument->table (WaveSynth/GrainSynth)
    double spp = 689.0625;
    int pixelsPerBeat = 32;

    static std::shared_ptr<Score> build (const Canvas&, const Tuning&, const TimeBase&,
                                         std::shared_ptr<const Instrument>,
                                         const std::vector<float>* rowGain = nullptr);
    // Convenience: a WaveSynth playing `table`
    static std::shared_ptr<Score> build (const Canvas&, const Tuning&, const TimeBase&,
                                         std::shared_ptr<const Wavetable> table,
                                         const std::vector<float>* rowGain = nullptr);
};

class ImageSynth
{
public:
    void prepare (double sampleRate);
    void setScore (std::shared_ptr<const Score> s);   // same thread as process()
    void resetPhases() { resetRows(); }               // after changing phaseMode/seed
    std::shared_ptr<const Score> getScore() const { return score; }

    void setRange (int startColumn, int endColumn, bool loop);   // end exclusive; -1 = to the end
    void setPositionColumns (double col);
    double getPositionColumns() const;
    bool isFinished() const { return finished; }

    // Writes (not adds) n samples.
    void process (float* left, float* right, int n);

    // Note-off: ramp every row to silence over `ms`, then finish.
    void release (float ms);
    bool isReleasing() const { return releasing; }

    float gain = 0.25f;          // master level before the overflow handler
    float rampMs = 4.0f;         // amplitude smoothing between columns (de-click)
    PhaseMode phaseMode = PhaseMode::LargeStereo;
    unsigned seed = 1234;
    double pitchRatio = 1.0;     // transposition applied to every row (MIDI notes, transpose)
    double sppOverride = 0.0;    // > 0: use this SPP instead of the score's (host tempo sync)

private:
    struct Row
    {
        double phL = 0, phR = 0;          // main oscillator phase (WaveSynth stereo phases, osc A, grain period)
        double phB = 0, phC = 0;          // MultiWave oscillators B and C
        double samplePos = 0;             // Sampler read position (in sample frames)
        int zone = -1;                    // MultiSampler zone chosen at note start
        long long age = 0;                // samples since the row's note started
        unsigned noise = 22222;           // per-row random generator (Fuzzy)
        float fuzz = 0;
        float curL = 0, curR = 0, tgtL = 0, tgtR = 0, stepL = 0, stepR = 0;
        int rampLeft = 0;
        // note envelope (attack / release), separate from column-to-column smoothing
        bool noteOn = false;
        float env = 0, envStep = 0, envTgt = 0;
        int envLeft = 0;
    };
    void generate (Row& st, double f, int seg, float* gl, float* gr, bool& stereoOut);
    void resetRows();
    double samplesPerColumn() const;

    std::shared_ptr<const Score> score;
    std::vector<Row> rows;
    double sr = 44100.0;
    double pos = 0;              // in samples
    int startCol = 0, endCol = -1;
    bool loop = false, finished = false;
    bool releasing = false, releaseApplied = false;
    int releaseLen = 0, releaseLeft = 0;
    int lastCol = -2;
    std::mt19937 rng { 1234 };
    std::vector<float> scratchL, scratchR;
};

// Offline render of the whole picture (or a column range). Output is raw float
// (may exceed 1.0); apply an overflow handler afterwards.
void renderScore (std::shared_ptr<const Score> score, double sampleRate, PhaseMode phase,
                  float gain, float rampMs, std::vector<float>& left, std::vector<float>& right,
                  int startColumn = 0, int endColumn = -1, int loops = 1);

// Overflow handlers
float normaliseTo (std::vector<float>& left, std::vector<float>& right, float peak = 0.97f); // returns applied gain
inline float softClip (float x)
{
    const float k = 0.8f, ax = std::fabs (x);
    if (ax <= k) return x;
    float y = k + (1.0f - k) * std::tanh ((ax - k) / (1.0f - k));
    return x < 0 ? -y : y;
}

} // namespace ps
