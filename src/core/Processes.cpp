#include "Processes.h"
#include <cmath>
#include <algorithm>
#include <functional>

namespace ps {

const char* transferModeName (TransferMode m)
{
    switch (m)
    {
        case TransferMode::Maximum: return "Maximum";
        case TransferMode::Blend: return "Blend";
        case TransferMode::Add: return "Additive";
        case TransferMode::Subtract: return "Subtractive";
        case TransferMode::Multiply: return "Multiply";
        case TransferMode::Minimum: return "Minimum";
        case TransferMode::Erase: return "Erase";
        case TransferMode::Difference: return "Differences";
        case TransferMode::FadeIn: return "Fade in";
        case TransferMode::FadeOut: return "Fade out";
        case TransferMode::FadeInOut: return "Fade in out";
        default: return "?";
    }
}

float transfer (float d, float s, float m, TransferMode mode, float t)
{
    float v = d;
    switch (mode)
    {
        case TransferMode::Maximum:    v = std::max (d, s * m); break;
        case TransferMode::Blend:      v = d + (s - d) * m; break;
        case TransferMode::Add:        v = d + s * m; break;
        case TransferMode::Subtract:   v = d - s * m; break;
        case TransferMode::Multiply:   v = d * (1.0f - m + m * s); break;
        case TransferMode::Minimum:    v = d + (std::min (d, s) - d) * m; break;
        case TransferMode::Erase:      v = d * (1.0f - m); break;
        case TransferMode::Difference: v = d + (std::fabs (d - s) - d) * m; break;
        case TransferMode::FadeIn:     v = d + (s - d) * m * t; break;
        case TransferMode::FadeOut:    v = d + (s - d) * m * (1.0f - t); break;
        case TransferMode::FadeInOut:  v = d + (s - d) * m * (1.0f - std::fabs (2.0f * t - 1.0f)); break;
        default: break;
    }
    return std::clamp (v, 0.0f, 1.0f);
}

void combine (Layer& dst, const Layer& src, int dx, int dy, TransferMode mode)
{
    const int W = dst.width(), H = dst.height();
    for (int y = 0; y < src.height(); ++y)
        for (int x = 0; x < src.width(); ++x)
        {
            int X = x + dx, Y = y + dy;
            if (X < 0 || Y < 0 || X >= W || Y >= H) continue;
            float t = src.width() > 1 ? (float) x / (src.width() - 1) : 0.0f;
            dst.r.at (X, Y) = transfer (dst.r.at (X, Y), src.r.at (x, y), 1.0f, mode, t);
            dst.g.at (X, Y) = transfer (dst.g.at (X, Y), src.g.at (x, y), 1.0f, mode, t);
        }
}

const char* processName (Process p)
{
    switch (p)
    {
        case Process::Blur: return "Blur";
        case Process::BlurMore: return "Blur More";
        case Process::TriangleFilter: return "Triangle Filter (solarize)";
        case Process::NoiseFilter: return "Noise Filter";
        case Process::EmbossLeft: return "Emboss Left";
        case Process::EmbossRight: return "Emboss Right";
        case Process::Quantize4: return "Quantize 4";
        case Process::TraceEdgesV: return "Trace Edges V";
        case Process::TraceEdgesH: return "Trace Edges H";
        case Process::RepeatTwice: return "Repeat Twice";
        case Process::ReverseTime: return "Reverse Time";
        case Process::TwiceFaster: return "Twice Faster";
        case Process::TwiceSlower: return "Twice Slower";
        case Process::SwapRedGreen: return "Swap Red and Green";
        case Process::Invert: return "Invert";
        case Process::Normalize: return "Normalize";
        case Process::Smooth: return "Smooth (time)";
        case Process::SmoothDecay: return "Smooth Decay";
        case Process::SmoothAttack: return "Smooth Attack";
        case Process::Interpolate: return "Interpolate";
        case Process::RemapOctavesFifths: return "Remap to Octaves and Fifths";
        case Process::LowerEvenLines: return "Lower Even Lines";
        case Process::LowerOddLines: return "Lower Odd Lines";
        case Process::AddFundamental: return "Add Fundamental";
        case Process::AddHarmonics: return "Add Harmonics (5)";
        case Process::AddHarmonics30: return "Add Harmonics (30)";
        case Process::Expand2: return "Expand 2";
        case Process::Expand4: return "Expand 4";
        case Process::Expand12: return "Expand 12";
        case Process::Contract: return "Contract";
        case Process::InvertPitch: return "Invert Pitch";
        case Process::HarmonicMaximum: return "Harmonic Maximum";
        case Process::OctaveUp: return "Transpose Octave Up";
        case Process::OctaveDown: return "Transpose Octave Down";
        case Process::FifthUp: return "Transpose Fifth Up";
        case Process::FifthDown: return "Transpose Fifth Down";
        case Process::MotionBlur: return "Motion Blur";
        case Process::QuantizeGrid: return "Quantize to Grid";
        case Process::Echo: return "Echo";
        case Process::PreEcho: return "Pre-Echo";
        case Process::Reverb: return "Reverb";
        case Process::Repeat: return "Repeat";
        case Process::GridFilter: return "Grid Filter";
        case Process::Pulse: return "Pulse";
        case Process::Saw: return "Saw";
        case Process::Shorten: return "Shorten";
        case Process::Attacks: return "Attacks";
        default: return "?";
    }
}

const char* processMenu (Process p)
{
    if (p < Process::RemapOctavesFifths) return "Process";
    if (p < Process::MotionBlur) return "Pitch";
    return "Hot Filters";
}

// ------------------------------------------------------------------ helpers
namespace {

using PlaneFn = std::function<void (Plane&)>;

void eachPlane (Layer& L, const PlaneFn& fn) { fn (L.r); fn (L.g); }

// Run fn(src, dst) where src is an unmodified copy of the plane.
void withCopy (Plane& p, const std::function<void (const Plane&, Plane&)>& fn)
{
    Plane src = p;
    fn (src, p);
}

float clamp01 (float v) { return std::clamp (v, 0.0f, 1.0f); }

void boxBlur (Plane& p, const Rect& r, int radius)
{
    withCopy (p, [&] (const Plane& s, Plane& d)
    {
        for (int y = r.y0; y < r.y1; ++y)
            for (int x = r.x0; x < r.x1; ++x)
            {
                double sum = 0; int n = 0;
                for (int j = -radius; j <= radius; ++j)
                    for (int i = -radius; i <= radius; ++i)
                    {
                        int X = x + i, Y = y + j;
                        if (X < r.x0 || X >= r.x1 || Y < r.y0 || Y >= r.y1) continue;
                        sum += s.at (X, Y); ++n;
                    }
                d.at (x, y) = (float) (sum / std::max (1, n));
            }
    });
}

// Move rows by a pitch ratio using the tuning (works for any frequency map).
void transposeRatio (Plane& p, const Rect& r, const Tuning& t, double ratio)
{
    withCopy (p, [&] (const Plane& s, Plane& d)
    {
        for (int y = r.y0; y < r.y1; ++y) for (int x = r.x0; x < r.x1; ++x) d.at (x, y) = 0;
        const int H = p.h;
        for (int y = r.y0; y < r.y1; ++y)
        {
            int row = H - 1 - y;
            int target = t.rowForFrequency (t.frequencyForRow (row) * ratio);
            int ty = H - 1 - target;
            if (ty < r.y0 || ty >= r.y1) continue;
            for (int x = r.x0; x < r.x1; ++x) d.at (x, ty) = std::max (d.at (x, ty), s.at (x, y));
        }
    });
}

} // namespace

// ------------------------------------------------------------- processes
void applyProcess (Layer& L, Rect r, Process p, const ProcessContext& ctx)
{
    r = r.clippedTo (L.width(), L.height());
    if (r.isEmpty()) return;
    const int gx = std::max (1, ctx.gridX);
    const int H = L.height();

    switch (p)
    {
        case Process::Blur:     eachPlane (L, [&] (Plane& P) { boxBlur (P, r, 1); }); break;
        case Process::BlurMore: eachPlane (L, [&] (Plane& P) { boxBlur (P, r, 2); }); break;

        case Process::TriangleFilter:
            eachPlane (L, [&] (Plane& P) {
                for (int y = r.y0; y < r.y1; ++y) for (int x = r.x0; x < r.x1; ++x)
                { float v = P.at (x, y); P.at (x, y) = v <= 0.5f ? 2 * v : 2 * (1 - v); } });
            break;

        case Process::NoiseFilter:
            eachPlane (L, [&] (Plane& P) { withCopy (P, [&] (const Plane& s, Plane& d) {
                for (int y = r.y0; y < r.y1; ++y) for (int x = r.x0; x < r.x1; ++x)
                {
                    if (s.at (x, y) == 0) continue;
                    bool lonely = true;
                    for (int j = -1; j <= 1 && lonely; ++j) for (int i = -1; i <= 1; ++i)
                        if ((i || j) && s.get (x + i, y + j) > 0) { lonely = false; break; }
                    if (lonely) d.at (x, y) = 0;
                } }); });
            break;

        case Process::EmbossLeft: case Process::EmbossRight:
        {
            int dir = p == Process::EmbossLeft ? -1 : 1;
            eachPlane (L, [&] (Plane& P) { withCopy (P, [&] (const Plane& s, Plane& d) {
                for (int y = r.y0; y < r.y1; ++y) for (int x = r.x0; x < r.x1; ++x)
                    d.at (x, y) = clamp01 (2 * s.at (x, y) - s.get (x + dir, y)); }); });
            break;
        }

        case Process::Quantize4: case Process::QuantizeGrid:
        {
            int q = p == Process::Quantize4 ? 4 : gx;
            eachPlane (L, [&] (Plane& P) {
                for (int y = r.y0; y < r.y1; ++y)
                    for (int x = r.x0; x < r.x1; x += q)
                    {
                        float m = 0; int e = std::min (r.x1, x + q);
                        for (int i = x; i < e; ++i) m = std::max (m, P.at (i, y));
                        for (int i = x; i < e; ++i) P.at (i, y) = m;
                    } });
            break;
        }

        case Process::TraceEdgesV: case Process::TraceEdgesH:
        {
            bool v = p == Process::TraceEdgesV;
            eachPlane (L, [&] (Plane& P) { withCopy (P, [&] (const Plane& s, Plane& d) {
                for (int y = r.y0; y < r.y1; ++y) for (int x = r.x0; x < r.x1; ++x)
                    d.at (x, y) = std::fabs (s.at (x, y) - (v ? s.get (x, y + 1) : s.get (x + 1, y))); }); });
            break;
        }

        case Process::RepeatTwice: case Process::TwiceFaster:
        {
            const int w = r.width(), half = (w + 1) / 2;
            eachPlane (L, [&] (Plane& P) { withCopy (P, [&] (const Plane& s, Plane& d) {
                for (int y = r.y0; y < r.y1; ++y)
                    for (int i = 0; i < w; ++i)
                    {
                        int k = i < half ? i : i - half;
                        bool second = i >= half;
                        float a = s.get (r.x0 + 2 * k, y), b = (r.x0 + 2 * k + 1 < r.x1) ? s.get (r.x0 + 2 * k + 1, y) : 0;
                        float v = std::max (a, b);
                        d.at (r.x0 + i, y) = (second && p == Process::TwiceFaster) ? 0.0f : v;
                    } }); });
            break;
        }

        case Process::TwiceSlower:
            eachPlane (L, [&] (Plane& P) { withCopy (P, [&] (const Plane& s, Plane& d) {
                for (int y = r.y0; y < r.y1; ++y)
                    for (int i = 0; i < r.width(); ++i) d.at (r.x0 + i, y) = s.at (r.x0 + i / 2, y); }); });
            break;

        case Process::ReverseTime:
            eachPlane (L, [&] (Plane& P) {
                for (int y = r.y0; y < r.y1; ++y) std::reverse (&P.at (r.x0, y), &P.at (r.x0, y) + r.width()); });
            break;

        case Process::SwapRedGreen:
            for (int y = r.y0; y < r.y1; ++y) for (int x = r.x0; x < r.x1; ++x) std::swap (L.r.at (x, y), L.g.at (x, y));
            break;

        case Process::Invert:
            eachPlane (L, [&] (Plane& P) {
                for (int y = r.y0; y < r.y1; ++y) for (int x = r.x0; x < r.x1; ++x) P.at (x, y) = 1 - P.at (x, y); });
            break;

        case Process::Normalize:
        {
            float lo = 1, hi = 0;
            eachPlane (L, [&] (Plane& P) {
                for (int y = r.y0; y < r.y1; ++y) for (int x = r.x0; x < r.x1; ++x)
                { lo = std::min (lo, P.at (x, y)); hi = std::max (hi, P.at (x, y)); } });
            if (hi - lo < 1e-6f) break;
            eachPlane (L, [&] (Plane& P) {
                for (int y = r.y0; y < r.y1; ++y) for (int x = r.x0; x < r.x1; ++x)
                    P.at (x, y) = (P.at (x, y) - lo) / (hi - lo); });
            break;
        }

        case Process::Smooth:
            eachPlane (L, [&] (Plane& P) { withCopy (P, [&] (const Plane& s, Plane& d) {
                for (int y = r.y0; y < r.y1; ++y) for (int x = r.x0; x < r.x1; ++x)
                    d.at (x, y) = 0.25f * s.get (x - 1, y) + 0.5f * s.at (x, y) + 0.25f * s.get (x + 1, y); }); });
            break;

        case Process::SmoothDecay: case Process::Reverb:
        {
            float k = p == Process::SmoothDecay ? 0.85f : (float) std::exp (-1.0 / gx);
            eachPlane (L, [&] (Plane& P) {
                for (int y = r.y0; y < r.y1; ++y)
                    for (int x = r.x0 + 1; x < r.x1; ++x) P.at (x, y) = std::max (P.at (x, y), P.at (x - 1, y) * k); });
            break;
        }

        case Process::SmoothAttack:
            eachPlane (L, [&] (Plane& P) {
                for (int y = r.y0; y < r.y1; ++y)
                    for (int x = r.x1 - 2; x >= r.x0; --x) P.at (x, y) = std::max (P.at (x, y), P.at (x + 1, y) * 0.85f); });
            break;

        case Process::Interpolate:
            eachPlane (L, [&] (Plane& P) {
                for (int y = r.y0; y < r.y1; ++y)
                {
                    float a = P.at (r.x0, y), b = P.at (r.x1 - 1, y);
                    for (int x = r.x0; x < r.x1; ++x)
                    {
                        float t = r.width() > 1 ? (float) (x - r.x0) / (r.width() - 1) : 0;
                        P.at (x, y) = a + (b - a) * t;
                    }
                } });
            break;

        case Process::RemapOctavesFifths:
        {
            if (! ctx.tuning) break;
            eachPlane (L, [&] (Plane& P) {
                for (int y = r.y0; y < r.y1; ++y)
                {
                    double f = ctx.tuning->frequencyForRow (H - 1 - y);
                    double c = std::fmod (1200.0 * std::log2 (f / ctx.tuning->masterHz) + 120000.0, 1200.0);
                    bool keep = c < 25 || c > 1175 || std::fabs (c - 702) < 25;
                    if (! keep) for (int x = r.x0; x < r.x1; ++x) P.at (x, y) *= 0.15f;
                } });
            break;
        }

        case Process::LowerEvenLines: case Process::LowerOddLines:
        {
            int parity = p == Process::LowerEvenLines ? 0 : 1;
            eachPlane (L, [&] (Plane& P) {
                for (int y = r.y0; y < r.y1; ++y)
                    if (((H - 1 - y) & 1) == parity)
                        for (int x = r.x0; x < r.x1; ++x) P.at (x, y) *= 0.5f; });
            break;
        }

        case Process::AddFundamental:
        {
            if (! ctx.tuning) break;
            int y = H - 1 - ctx.tuning->rowForFrequency (ctx.tuning->masterHz);
            if (y < r.y0 || y >= r.y1) break;
            eachPlane (L, [&] (Plane& P) { for (int x = r.x0; x < r.x1; ++x) P.at (x, y) = 1.0f; });
            break;
        }

        case Process::AddHarmonics: case Process::AddHarmonics30:
        {
            if (! ctx.tuning) break;
            int count = p == Process::AddHarmonics ? 5 : 30;
            eachPlane (L, [&] (Plane& P) { withCopy (P, [&] (const Plane& s, Plane& d) {
                for (int y = r.y0; y < r.y1; ++y)
                {
                    double f = ctx.tuning->frequencyForRow (H - 1 - y);
                    for (int k = 2; k <= count + 1; ++k)
                    {
                        int ty = H - 1 - ctx.tuning->rowForFrequency (f * k);
                        if (ty < r.y0 || ty >= r.y1 || ty == y) continue;
                        float g = 1.0f / k;
                        for (int x = r.x0; x < r.x1; ++x)
                            d.at (x, ty) = std::max (d.at (x, ty), s.at (x, y) * g);
                    }
                } }); });
            break;
        }

        case Process::Expand2: case Process::Expand4: case Process::Expand12: case Process::Contract:
        {
            eachPlane (L, [&] (Plane& P) { withCopy (P, [&] (const Plane& s, Plane& d) {
                for (int y = r.y0; y < r.y1; ++y) for (int x = r.x0; x < r.x1; ++x) d.at (x, y) = 0;
                for (int y = r.y0; y < r.y1; ++y)
                {
                    int rel = (r.y1 - 1) - y;     // distance from the region's bottom
                    int nrel; float g = 1.0f;
                    switch (p)
                    {
                        case Process::Expand2: nrel = rel * 2; break;
                        case Process::Expand4: nrel = rel * 4; break;
                        case Process::Expand12: nrel = rel * 12; break;
                        default: nrel = rel / 2; g = 0.75f; break;
                    }
                    int ty = (r.y1 - 1) - nrel;
                    if (ty < r.y0) continue;
                    for (int x = r.x0; x < r.x1; ++x) d.at (x, ty) = std::max (d.at (x, ty), s.at (x, y) * g);
                } }); });
            break;
        }

        case Process::InvertPitch:
            eachPlane (L, [&] (Plane& P) {
                for (int x = r.x0; x < r.x1; ++x)
                    for (int i = 0; i < r.height() / 2; ++i) std::swap (P.at (x, r.y0 + i), P.at (x, r.y1 - 1 - i)); });
            break;

        case Process::HarmonicMaximum:
            eachPlane (L, [&] (Plane& P) {
                for (int y = r.y0; y < r.y1; ++y)
                {
                    float m = 0;
                    for (int x = r.x0; x < r.x1; ++x) m = std::max (m, P.at (x, y));
                    for (int x = r.x0; x < r.x1; ++x) P.at (x, y) = m;
                } });
            break;

        case Process::OctaveUp: case Process::OctaveDown: case Process::FifthUp: case Process::FifthDown:
        {
            if (! ctx.tuning) break;
            double ratio = p == Process::OctaveUp ? 2.0 : p == Process::OctaveDown ? 0.5
                         : p == Process::FifthUp ? 1.5 : 1.0 / 1.5;
            eachPlane (L, [&] (Plane& P) { transposeRatio (P, r, *ctx.tuning, ratio); });
            break;
        }

        case Process::MotionBlur:
            eachPlane (L, [&] (Plane& P) { withCopy (P, [&] (const Plane& s, Plane& d) {
                for (int y = r.y0; y < r.y1; ++y) for (int x = r.x0; x < r.x1; ++x)
                {
                    float acc = 0; int n = 0;
                    for (int i = -gx / 2; i <= gx / 2; ++i)
                        if (x + i >= r.x0 && x + i < r.x1) { acc += s.at (x + i, y); ++n; }
                    d.at (x, y) = acc / std::max (1, n);
                } }); });
            break;

        case Process::Echo: case Process::PreEcho:
        {
            int dir = p == Process::Echo ? 1 : -1;
            eachPlane (L, [&] (Plane& P) { withCopy (P, [&] (const Plane& s, Plane& d) {
                for (int k = 1; k <= 4; ++k)
                {
                    float g = std::pow (0.5f, (float) k);
                    for (int y = r.y0; y < r.y1; ++y) for (int x = r.x0; x < r.x1; ++x)
                    {
                        int X = x + dir * k * gx;
                        if (X < r.x0 || X >= r.x1) continue;
                        d.at (X, y) = std::max (d.at (X, y), s.at (x, y) * g);
                    }
                } }); });
            break;
        }

        case Process::Repeat:
            eachPlane (L, [&] (Plane& P) {
                for (int y = r.y0; y < r.y1; ++y)
                    for (int x = r.x0 + gx; x < r.x1; ++x) P.at (x, y) = P.at (r.x0 + (x - r.x0) % gx, y); });
            break;

        case Process::GridFilter:
            if (ctx.grid) filterWithPlane (L, r, *ctx.grid, false);
            break;

        case Process::Pulse:
            eachPlane (L, [&] (Plane& P) {
                for (int y = r.y0; y < r.y1; ++y) for (int x = r.x0; x < r.x1; ++x)
                    if (((x - r.x0) / gx) % 2 == 1) P.at (x, y) = 0; });
            break;

        case Process::Saw:
            eachPlane (L, [&] (Plane& P) {
                for (int y = r.y0; y < r.y1; ++y) for (int x = r.x0; x < r.x1; ++x)
                    P.at (x, y) *= 1.0f - (float) ((x - r.x0) % gx) / gx; });
            break;

        case Process::Shorten:
            eachPlane (L, [&] (Plane& P) { withCopy (P, [&] (const Plane& s, Plane& d) {
                for (int y = r.y0; y < r.y1; ++y) for (int x = r.x0; x < r.x1; ++x)
                    if (s.at (x, y) > 0 && s.get (x + 1, y) == 0) d.at (x, y) = 0; }); });
            break;

        case Process::Attacks:
            eachPlane (L, [&] (Plane& P) { withCopy (P, [&] (const Plane& s, Plane& d) {
                for (int y = r.y0; y < r.y1; ++y) for (int x = r.x0; x < r.x1; ++x)
                {
                    float v = s.at (x, y);
                    if (v > 0.1f && s.get (x - 1, y) == 0) d.at (x, y) = std::min (1.0f, v * 1.5f);
                } }); });
            break;

        default: break;
    }

    // keep everything in range
    eachPlane (L, [&] (Plane& P) {
        for (int y = r.y0; y < r.y1; ++y) for (int x = r.x0; x < r.x1; ++x) P.at (x, y) = clamp01 (P.at (x, y)); });
}

void contrastLuminance (Layer& L, Rect r, float contrast, float luminance)
{
    r = r.clippedTo (L.width(), L.height());
    eachPlane (L, [&] (Plane& P) {
        for (int y = r.y0; y < r.y1; ++y) for (int x = r.x0; x < r.x1; ++x)
        {
            float v = P.at (x, y);
            if (v <= 0) continue;   // protect black (silence stays silent)
            P.at (x, y) = clamp01 ((v - 0.5f) * contrast + 0.5f + luminance);
        } });
}

void offsetWrap (Layer& L, Rect r, int dx, int dy)
{
    r = r.clippedTo (L.width(), L.height());
    if (r.isEmpty()) return;
    eachPlane (L, [&] (Plane& P) { withCopy (P, [&] (const Plane& s, Plane& d) {
        const int w = r.width(), h = r.height();
        for (int y = 0; y < h; ++y) for (int x = 0; x < w; ++x)
        {
            int sx = ((x - dx) % w + w) % w, sy = ((y - dy) % h + h) % h;
            d.at (r.x0 + x, r.y0 + y) = s.at (r.x0 + sx, r.y0 + sy);
        } }); });
}

void fill (Layer& L, Rect r, float red, float green)
{
    r = r.clippedTo (L.width(), L.height());
    for (int y = r.y0; y < r.y1; ++y) for (int x = r.x0; x < r.x1; ++x) { L.r.at (x, y) = red; L.g.at (x, y) = green; }
}

void clearRect (Layer& L, Rect r) { fill (L, r, 0, 0); }

void fitToScale (Layer& L, Rect r, const Tuning& t, const std::vector<int>& pcs, int key, bool fit)
{
    r = r.clippedTo (L.width(), L.height());
    const int H = L.height();
    auto inScale = [&] (int row)
    {
        double f = t.frequencyForRow (row);
        double midi = 69.0 + 12.0 * std::log2 (f / 440.0);
        double nearest = std::round (midi);
        if (std::fabs (midi - nearest) > 0.3) return false;   // not near a semitone at all
        int pc = (((int) nearest - key) % 12 + 12) % 12;
        return std::find (pcs.begin(), pcs.end(), pc) != pcs.end();
    };
    eachPlane (L, [&] (Plane& P) { withCopy (P, [&] (const Plane& s, Plane& d) {
        for (int y = r.y0; y < r.y1; ++y) for (int x = r.x0; x < r.x1; ++x) d.at (x, y) = 0;
        for (int y = r.y0; y < r.y1; ++y)
        {
            int row = H - 1 - y;
            int target = row;
            if (! inScale (row))
            {
                if (! fit) continue;
                target = -1;
                for (int k = 1; k < 64 && target < 0; ++k)
                {
                    if (inScale (row - k)) target = row - k;
                    else if (inScale (row + k)) target = row + k;
                }
                if (target < 0) continue;
            }
            int ty = H - 1 - target;
            if (ty < r.y0 || ty >= r.y1) continue;
            for (int x = r.x0; x < r.x1; ++x) d.at (x, ty) = std::max (d.at (x, ty), s.at (x, y));
        } }); });
}

void filterWithPlane (Layer& L, Rect r, const Plane& p, bool invert)
{
    r = r.clippedTo (L.width(), L.height());
    eachPlane (L, [&] (Plane& P) {
        for (int y = r.y0; y < r.y1; ++y) for (int x = r.x0; x < r.x1; ++x)
        {
            float g = std::clamp (p.get (x, y), 0.0f, 1.0f);
            P.at (x, y) *= invert ? 1.0f - g : g;
        } });
}

// ------------------------------------------------------- displacement ----
void displacePlane (Plane& P, Rect r, const Plane& map, float ax, float ay, bool aa)
{
    r = r.clippedTo (P.w, P.h);
    if (r.isEmpty() || map.w == 0 || map.h == 0) return;
    Plane src = P;
    auto mapAt = [&] (int x, int y)
    {
        double u = (x - r.x0 + 0.5) / r.width() * map.w - 0.5;
        double v = (y - r.y0 + 0.5) / r.height() * map.h - 0.5;
        int iu = (int) std::floor (u), iv = (int) std::floor (v);
        double fu = u - iu, fv = v - iv;
        auto m = [&] (int a, int b) { return (double) map.at (std::clamp (a, 0, map.w - 1), std::clamp (b, 0, map.h - 1)); };
        return m (iu, iv) * (1 - fu) * (1 - fv) + m (iu + 1, iv) * fu * (1 - fv) + m (iu, iv + 1) * (1 - fu) * fv + m (iu + 1, iv + 1) * fu * fv;
    };
    for (int y = r.y0; y < r.y1; ++y)
        for (int x = r.x0; x < r.x1; ++x)
        {
            const double d = (mapAt (x, y) - 0.5) * 2.0;     // -1 .. 1
            // white (+1): content moves right (later) and up (higher pitch = smaller y)
            const double sx = x - d * ax, sy = y + d * ay;
            float v;
            if (aa)
            {
                int ix = (int) std::floor (sx), iy = (int) std::floor (sy);
                float fx = (float) (sx - ix), fy = (float) (sy - iy);
                v = src.get (ix, iy) * (1 - fx) * (1 - fy) + src.get (ix + 1, iy) * fx * (1 - fy)
                  + src.get (ix, iy + 1) * (1 - fx) * fy + src.get (ix + 1, iy + 1) * fx * fy;
            }
            else
                v = src.get ((int) std::lround (sx), (int) std::lround (sy));
            P.at (x, y) = std::clamp (v, 0.0f, 1.0f);
        }
}

void displace (Layer& L, Rect r, const Plane& map, float ax, float ay, bool aa)
{
    displacePlane (L.r, r, map, ax, ay, aa);
    displacePlane (L.g, r, map, ax, ay, aa);
}

const char* displacementMapName (DisplacementMap m)
{
    switch (m)
    {
        case DisplacementMap::Vibrato: return "Vibrato (4 cycles along time)";
        case DisplacementMap::VibratoFast: return "Fast vibrato (16 cycles)";
        case DisplacementMap::BendUp: return "Pitch bend up (ramp along time)";
        case DisplacementMap::BendDown: return "Pitch bend down";
        case DisplacementMap::Strum: return "Strum (delay grows with pitch)";
        case DisplacementMap::Waves: return "Diagonal waves";
        case DisplacementMap::Ripple: return "Ripple (radial)";
        case DisplacementMap::SmoothNoise: return "Smooth noise";
        case DisplacementMap::RandomSteps: return "Random steps";
        default: return "?";
    }
}

Plane makeDisplacementMap (DisplacementMap m, int w, int h, unsigned seed)
{
    Plane p; p.resize (w, h);
    // value noise on a coarse lattice, smoothly interpolated
    const int gw = 9, gh = 5;
    std::vector<float> lattice ((size_t) gw * gh);
    unsigned st = seed * 2654435761u + 1u;
    for (auto& v : lattice) { st = st * 1664525u + 1013904223u; v = (float) (st >> 8) / 16777216.0f; }
    auto noise = [&] (double u, double v)
    {
        double x = u * (gw - 1), y = v * (gh - 1);
        int ix = std::min ((int) x, gw - 2), iy = std::min ((int) y, gh - 2);
        double fx = x - ix, fy = y - iy;
        fx = fx * fx * (3 - 2 * fx); fy = fy * fy * (3 - 2 * fy);
        auto L = [&] (int a, int b) { return (double) lattice[(size_t) (b * gw + a)]; };
        return L (ix, iy) * (1 - fx) * (1 - fy) + L (ix + 1, iy) * fx * (1 - fy) + L (ix, iy + 1) * (1 - fx) * fy + L (ix + 1, iy + 1) * fx * fy;
    };
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x)
        {
            const double u = (x + 0.5) / w, v = 1.0 - (y + 0.5) / h;   // v: 0 = bottom (low pitch)
            double val = 0.5;
            switch (m)
            {
                case DisplacementMap::Vibrato:     val = 0.5 + 0.5 * std::sin (2 * M_PI * 4 * u); break;
                case DisplacementMap::VibratoFast: val = 0.5 + 0.5 * std::sin (2 * M_PI * 16 * u); break;
                case DisplacementMap::BendUp:      val = 0.5 + 0.5 * u; break;
                case DisplacementMap::BendDown:    val = 0.5 - 0.5 * u; break;
                case DisplacementMap::Strum:       val = 0.5 + 0.5 * v; break;
                case DisplacementMap::Waves:       val = 0.5 + 0.5 * std::sin (2 * M_PI * (3 * u + 2 * v)); break;
                case DisplacementMap::Ripple:
                {
                    double dx = u - 0.5, dy = (v - 0.5) * h / w, rr = std::sqrt (dx * dx + dy * dy);
                    val = 0.5 + 0.5 * std::cos (2 * M_PI * 6 * rr) * std::exp (-3 * rr);
                    break;
                }
                case DisplacementMap::SmoothNoise: val = noise (u, v); break;
                case DisplacementMap::RandomSteps: val = noise (std::floor (u * 8) / 8 + 0.06, std::floor (v * 4) / 4 + 0.1); break;
                default: break;
            }
            p.at (x, y) = (float) std::clamp (val, 0.0, 1.0);
        }
    return p;
}

// ------------------------------------------------------- amplitude map ----
std::vector<float> amplitudeMapGains (const std::vector<float>& curve, float gain, int rows)
{
    std::vector<float> g ((size_t) std::max (0, rows), gain);
    if (curve.size() < 2 || rows <= 0) return g;
    for (int r = 0; r < rows; ++r)
    {
        double x = rows > 1 ? (double) r / (rows - 1) * (curve.size() - 1) : 0.0;
        size_t i = std::min ((size_t) x, curve.size() - 2);
        double f = x - i;
        double y = curve[i] * (1 - f) + curve[i + 1] * f;
        double m = y >= 0.5 ? std::pow (2.0, (y - 0.5) * 4.0) : (y / 0.5) * (y / 0.5);   // 0.5 -> x1, 1 -> x4 (+12 dB), 0 -> silent
        g[(size_t) r] = (float) (m * gain);
    }
    return g;
}

} // namespace ps
