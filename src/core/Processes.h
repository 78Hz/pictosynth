// Picture processes: image-domain operations with musical meaning.
// All operate on a Layer (both channels) inside a rectangle (image coords).
#pragma once
#include "Canvas.h"
#include "Tuning.h"

namespace ps {

enum class TransferMode
{
    Maximum = 0, Blend, Add, Subtract, Multiply, Minimum, Erase, Difference,
    FadeIn, FadeOut, FadeInOut, NumModes
};
const char* transferModeName (TransferMode m);

// Combine one value with a source value under a coverage `m` (0..1).
// For the Fade modes `t` is the horizontal position 0..1 across the source.
float transfer (float dst, float src, float m, TransferMode mode, float t = 0.0f);

// Paste/combine `src` (whole layer) into `dst` at offset (dx,dy).
void combine (Layer& dst, const Layer& src, int dx, int dy, TransferMode mode);

enum class Process
{
    // Processes & Effects
    Blur, BlurMore, TriangleFilter, NoiseFilter, EmbossLeft, EmbossRight, Quantize4,
    TraceEdgesV, TraceEdgesH, RepeatTwice, ReverseTime, TwiceFaster, TwiceSlower,
    SwapRedGreen, Invert, Normalize, Smooth, SmoothDecay, SmoothAttack, Interpolate,
    // Pitch & Harmonics
    RemapOctavesFifths, LowerEvenLines, LowerOddLines, AddFundamental, AddHarmonics,
    AddHarmonics30, Expand2, Expand4, Expand12, Contract, InvertPitch, HarmonicMaximum,
    OctaveUp, OctaveDown, FifthUp, FifthDown,
    // Hot filters (time-domain, spaced by the effects grid interval)
    MotionBlur, QuantizeGrid, Echo, PreEcho, Reverb, Repeat, GridFilter, Pulse, Saw,
    Shorten, Attacks,
    NumProcesses
};
const char* processName (Process p);
const char* processMenu (Process p);   // "Process", "Pitch" or "Hot Filters"

struct ProcessContext
{
    const Tuning* tuning = nullptr;
    const Plane* grid = nullptr;   // for GridFilter
    int gridX = 8;                 // effects grid interval (pixels)
    int canvasHeight = 0;
};

void applyProcess (Layer& layer, Rect r, Process p, const ProcessContext& ctx);

// Parametrised helpers used by dialogs/tools
void contrastLuminance (Layer& layer, Rect r, float contrast, float luminance); // contrast 1 = none
void offsetWrap (Layer& layer, Rect r, int dx, int dy);
void fill (Layer& layer, Rect r, float red, float green);
void clearRect (Layer& layer, Rect r);
// Keep only rows whose pitch class is in `pitchClasses` (semitone tunings),
// or move them to the nearest allowed row (fit = true).
void fitToScale (Layer& layer, Rect r, const Tuning& t, const std::vector<int>& pitchClasses,
                 int key, bool fit);
void filterWithPlane (Layer& layer, Rect r, const Plane& p, bool invert);   // multiply

// ---- Displacement maps
// The map (any size) is stretched over the rectangle. Grey (0.5) leaves pixels where
// they are; white moves content up in pitch / later in time by amountY / amountX
// pixels, black moves it the opposite way. antiAlias = bilinear (smooth bends),
// otherwise nearest pixel (lines break at edges of the map).
void displace (Layer& layer, Rect r, const Plane& map, float amountX, float amountY, bool antiAlias);
void displacePlane (Plane& p, Rect r, const Plane& map, float amountX, float amountY, bool antiAlias);

enum class DisplacementMap { Vibrato, VibratoFast, BendUp, BendDown, Strum, Waves, Ripple, SmoothNoise, RandomSteps, NumMaps };
const char* displacementMapName (DisplacementMap m);
Plane makeDisplacementMap (DisplacementMap m, int w = 256, int h = 128, unsigned seed = 7);

// ---- Amplitude map
// curve: values 0..1 sampled evenly over pixel height (first = bottom row, last = top row);
// 0.5 = unchanged, 1 = +12 dB, 0 = silent. gain: overall factor (1 = 100% = 0 dB).
std::vector<float> amplitudeMapGains (const std::vector<float>& curve, float gain, int rows);

} // namespace ps
