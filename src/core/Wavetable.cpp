#include "Wavetable.h"
#include "FFT.h"
#include <cmath>
#include <algorithm>

namespace ps {

Wavetable::Wavetable() { setCycle (preset (Preset::Sine)); }
Wavetable::Wavetable (const std::vector<float>& c) { setCycle (c); }

void Wavetable::setCycle (const std::vector<float>& cycle)
{
    base.assign (N, 0.0f);
    if (! cycle.empty())
        for (int i = 0; i < N; ++i)
        {
            double p = (double) i * cycle.size() / N;
            size_t a = (size_t) p % cycle.size(), b = (a + 1) % cycle.size();
            double f = p - std::floor (p);
            base[(size_t) i] = (float) (cycle[a] * (1 - f) + cycle[b] * f);
        }
    removeDC (base);
    normalise (base);
    buildMips();
}

void Wavetable::buildMips()
{
    std::vector<std::complex<double>> spec (N);
    for (int i = 0; i < N; ++i) spec[(size_t) i] = base[(size_t) i];
    fft (spec);

    mips.clear(); mipMaxHarmonic.clear();
    for (int maxH = N / 2 - 1; maxH >= 1; maxH /= 2)
    {
        std::vector<std::complex<double>> s (spec);
        for (int k = maxH + 1; k <= N - maxH - 1; ++k) s[(size_t) k] = 0;
        s[0] = 0;
        fft (s, true);
        std::vector<float> t ((size_t) N + 1);
        for (int i = 0; i < N; ++i) t[(size_t) i] = (float) s[(size_t) i].real();
        t[(size_t) N] = t[0];             // guard sample for interpolation
        mips.push_back (std::move (t));
        mipMaxHarmonic.push_back (maxH);
    }
}

const float* Wavetable::tableFor (double hz, double sampleRate) const
{
    const double nyq = 0.5 * sampleRate;
    for (size_t k = 0; k < mips.size(); ++k)
        if (mipMaxHarmonic[k] * hz < nyq) return mips[k].data();
    return mips.back().data();
}

std::vector<float> Wavetable::fromHarmonics (const std::vector<float>& amps)
{
    std::vector<float> c (N, 0.0f);
    for (size_t h = 0; h < amps.size(); ++h)
        if (amps[h] != 0.0f)
            for (int i = 0; i < N; ++i)
                c[(size_t) i] += amps[h] * (float) std::sin (2.0 * M_PI * (h + 1) * i / N);
    normalise (c);
    return c;
}

const char* Wavetable::presetName (Preset p)
{
    switch (p)
    {
        case Preset::Sine: return "Sine";
        case Preset::Triangle: return "Triangle";
        case Preset::Saw: return "Saw";
        case Preset::Square: return "Square";
        case Preset::Organ: return "Organ";
        case Preset::Bell: return "Bell";
        case Preset::Hollow: return "Hollow";
        case Preset::Pulse25: return "Pulse 25%";
        default: return "?";
    }
}

std::vector<float> Wavetable::preset (Preset p)
{
    std::vector<float> a;
    const int H = 256;
    switch (p)
    {
        case Preset::Sine: a = { 1.0f }; break;
        case Preset::Saw: for (int h = 1; h <= H; ++h) a.push_back (1.0f / h); break;
        case Preset::Square: for (int h = 1; h <= H; ++h) a.push_back (h % 2 ? 1.0f / h : 0.0f); break;
        case Preset::Triangle:
            for (int h = 1; h <= H; ++h)
                a.push_back (h % 2 ? (((h - 1) / 2) % 2 ? -1.0f : 1.0f) / (float) (h * h) : 0.0f);
            break;
        case Preset::Organ: a = { 1.0f, 0.5f, 0.0f, 0.35f, 0.0f, 0.0f, 0.0f, 0.25f }; break;
        case Preset::Bell: a = { 1.0f, 0.0f, 0.6f, 0.0f, 0.4f, 0.0f, 0.3f, 0.0f, 0.2f, 0.15f, 0.0f, 0.1f }; break;
        case Preset::Hollow: for (int h = 1; h <= 32; ++h) a.push_back (h % 2 ? 1.0f / std::sqrt ((float) h) : 0.0f); break;
        case Preset::Pulse25:
        {
            // 25% duty pulse, built in the time domain; the mip levels band-limit it
            std::vector<float> c (N);
            for (int i = 0; i < N; ++i) c[(size_t) i] = i < N / 4 ? 1.0f : -1.0f;
            removeDC (c); normalise (c);
            return c;
        }
        default: a = { 1.0f };
    }
    return fromHarmonics (a);
}

void Wavetable::normalise (std::vector<float>& c)
{
    float m = 0;
    for (float v : c) m = std::max (m, std::fabs (v));
    if (m > 1e-9f) for (auto& v : c) v /= m;
}

void Wavetable::removeDC (std::vector<float>& c)
{
    if (c.empty()) return;
    double s = 0; for (float v : c) s += v;
    float mean = (float) (s / c.size());
    for (auto& v : c) v -= mean;
}

void Wavetable::reverse (std::vector<float>& c) { std::reverse (c.begin(), c.end()); }

static void filterHarmonics (std::vector<float>& c, bool low)
{
    const size_t n = c.size();
    size_t p2 = 1; while (p2 < n) p2 <<= 1;
    std::vector<std::complex<double>> s (p2);
    for (size_t i = 0; i < p2; ++i) s[i] = c[i * n / p2];
    fft (s);
    const double cutoff = 8.0;  // gentle one-pole style curve around the 8th harmonic
    for (size_t k = 1; k < p2 / 2; ++k)
    {
        double r = (double) k / cutoff;
        double g = low ? 1.0 / std::sqrt (1.0 + r * r) : r / std::sqrt (1.0 + r * r);
        s[k] *= g; s[p2 - k] *= g;
    }
    s[0] = 0;
    fft (s, true);
    for (size_t i = 0; i < n; ++i) c[i] = (float) s[i * p2 / n].real();
    Wavetable::normalise (c);
}

void Wavetable::lowPass (std::vector<float>& c)  { filterHarmonics (c, true); }
void Wavetable::highPass (std::vector<float>& c) { filterHarmonics (c, false); }

void Wavetable::smoothJoin (std::vector<float>& c)
{
    const size_t n = c.size(), k = std::max<size_t> (2, n / 32);
    for (size_t i = 0; i < k; ++i)
    {
        float f = (float) i / k;
        float a = c[i], b = c[n - k + i];
        float mid = 0.5f * (c[0] + c[n - 1]);
        c[i] = mid * (1 - f) + a * f;
        c[n - k + i] = b * (1 - f) + mid * f;
    }
}

} // namespace ps
