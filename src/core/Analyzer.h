// Sound -> picture: short-time Fourier analysis mapped into the current
// tuning space and picture width ("Analyze Spectrum"). Like the original, this
// is an approximation, not a perfect re-creation of the source.
#pragma once
#include "Canvas.h"
#include "Tuning.h"
#include "ImageSynth.h"

namespace ps {

struct AnalyzeSettings
{
    int fftSize = 8192;          // power of two; larger = better low-frequency resolution
    bool logAmplitude = false;   // false: brightness = linear amplitude (best for resynthesis)
    float dbRange = 60.0f;       // used when logAmplitude is true
    bool fitDurationToCanvas = true;  // adjust SPP so the picture lasts as long as the sound
    bool toGrid = false;         // write into the grid layer instead of the active layer
};

// left/right may be the same pointer for mono sources.
// Returns the SPP used (and writes it to `timeBase` when fitDurationToCanvas).
double analyzeToCanvas (const float* left, const float* right, int numSamples, double sampleRate,
                        const Tuning& tuning, TimeBase& timeBase, Canvas& canvas,
                        const AnalyzeSettings& settings = {});

} // namespace ps
