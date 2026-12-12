#include "Analyzer.h"
#include "FFT.h"
#include <cmath>
#include <algorithm>

namespace ps {

static void analyzeChannel (const float* x, int numSamples, double sr, const Tuning& tuning,
                            double spcAtSr, int w, int h, int fftSize, std::vector<float>& out)
{
    out.assign ((size_t) w * h, 0.0f);
    std::vector<double> win ((size_t) fftSize);
    double wsum = 0;
    for (int i = 0; i < fftSize; ++i)
    {
        win[(size_t) i] = 0.5 - 0.5 * std::cos (2.0 * M_PI * i / (fftSize - 1));
        wsum += win[(size_t) i];
    }
    const double binHz = sr / fftSize;

    // Precompute the bin band each row collects energy from: halfway (geometric)
    // to its neighbours, at least the single nearest bin.
    std::vector<int> lo ((size_t) h), hi ((size_t) h);
    for (int r = 0; r < h; ++r)
    {
        double f = tuning.frequencyForRow (r);
        double fl = std::sqrt (f * std::max (1e-3, tuning.frequencyForRow (r - 1)));
        double fh = std::sqrt (f * tuning.frequencyForRow (r + 1));
        int c = (int) std::lround (f / binHz);
        lo[(size_t) r] = std::max (1, std::min (c, (int) std::ceil (fl / binHz)));
        hi[(size_t) r] = std::min (fftSize / 2 - 1, std::max (c, (int) std::floor (fh / binHz)));
        if (f >= sr * 0.5) { lo[(size_t) r] = 1; hi[(size_t) r] = 0; } // out of range: silent
    }

    std::vector<std::complex<double>> buf ((size_t) fftSize);
    std::vector<double> mag ((size_t) fftSize / 2);
    for (int col = 0; col < w; ++col)
    {
        const double centre = (col + 0.5) * spcAtSr;
        const int start = (int) std::lround (centre) - fftSize / 2;
        for (int i = 0; i < fftSize; ++i)
        {
            int s = start + i;
            double v = (s >= 0 && s < numSamples) ? x[s] : 0.0;
            buf[(size_t) i] = v * win[(size_t) i];
        }
        fft (buf);
        for (int k = 0; k < fftSize / 2; ++k)
            mag[(size_t) k] = 2.0 * std::abs (buf[(size_t) k]) / wsum;   // sinusoid amplitude

        for (int r = 0; r < h; ++r)
        {
            double m = 0;
            for (int k = lo[(size_t) r]; k <= hi[(size_t) r]; ++k) m = std::max (m, mag[(size_t) k]);
            out[(size_t) col * h + r] = (float) m;
        }
    }
}

double analyzeToCanvas (const float* left, const float* right, int numSamples, double sampleRate,
                        const Tuning& tuning, TimeBase& tb, Canvas& canvas, const AnalyzeSettings& st)
{
    const int w = canvas.width(), h = canvas.height();
    int fftSize = st.fftSize;
    if (! isPowerOfTwo ((size_t) fftSize)) fftSize = 8192;

    double spp = tb.spp;
    if (st.fitDurationToCanvas)
    {
        spp = (double) numSamples * 44100.0 / sampleRate / w;
        tb.spp = spp;
    }
    const double spcAtSr = spp * sampleRate / 44100.0;

    std::vector<float> aL, aR;
    analyzeChannel (left, numSamples, sampleRate, tuning, spcAtSr, w, h, fftSize, aL);
    const bool stereoSrc = right && right != left;
    if (stereoSrc) analyzeChannel (right, numSamples, sampleRate, tuning, spcAtSr, w, h, fftSize, aR);
    else aR = aL;

    // Brightness = amplitude, scaled so that a full-scale sinusoid is white.
    // Several neighbouring bins can feed one row, so we also cap at 1.
    auto toBrightness = [&] (float a) -> float
    {
        if (! st.logAmplitude) return std::min (1.0f, a);
        if (a <= 0) return 0.0f;
        float db = 20.0f * std::log10 (a);
        return std::clamp (1.0f + db / st.dbRange, 0.0f, 1.0f);
    };

    if (st.toGrid)
    {
        for (int x = 0; x < w; ++x)
            for (int r = 0; r < h; ++r)
                canvas.grid.at (x, canvas.rowToY (r)) =
                    toBrightness (std::max (aL[(size_t) x * h + r], aR[(size_t) x * h + r]));
        return spp;
    }

    auto& layer = canvas.active();
    const bool stereoPic = canvas.isStereo();
    for (int x = 0; x < w; ++x)
        for (int r = 0; r < h; ++r)
        {
            size_t i = (size_t) x * h + r;
            int y = canvas.rowToY (r);
            float l = toBrightness (aL[i]), rr = toBrightness (aR[i]);
            if (! stereoPic) l = rr = std::max (l, rr);
            layer.r.at (x, y) = l;
            layer.g.at (x, y) = rr;
        }
    return spp;
}

} // namespace ps
