#include "ImageFilter.h"
#include "FFT.h"
#include <cmath>
#include <algorithm>

namespace ps {

std::shared_ptr<FilterPicture> FilterPicture::build (const Canvas& c, const Tuning& t)
{
    auto p = std::make_shared<FilterPicture>();
    p->w = c.width(); p->h = c.height();
    c.compositeColumns (p->gainL, p->gainR);
    for (auto& v : p->gainL) v = brightnessToGain (v);
    for (auto& v : p->gainR) v = brightnessToGain (v);
    p->freqs.resize ((size_t) p->h);
    for (int r = 0; r < p->h; ++r) p->freqs[(size_t) r] = t.frequencyForRow (r);
    return p;
}

void StreamingImageFilter::setSource (const float* l, const float* r, int len, double sampleRate)
{
    srcL = l; srcR = r; length = std::max (0, len); sr = sampleRate;
    binsValid = false;
    seek (0);
}

void StreamingImageFilter::setPicture (std::shared_ptr<const FilterPicture> p)
{
    const bool sameRows = pic && p && pic->freqs == p->freqs;
    pic = std::move (p);
    if (! sameRows) binsValid = false;
}

void StreamingImageFilter::prepareBins()
{
    const int N = fftSize;
    window.resize ((size_t) N);
    for (int n = 0; n < N; ++n) window[(size_t) n] = (float) std::sqrt (0.5 - 0.5 * std::cos (2.0 * M_PI * n / N));
    binRow.assign ((size_t) N / 2 + 1, 0);
    binFrac.assign ((size_t) N / 2 + 1, 0.0f);
    if (pic && pic->h > 0)
    {
        const auto& f = pic->freqs;
        const int h = pic->h;
        for (int k = 0; k <= N / 2; ++k)
        {
            const double hz = k * sr / N;
            if (hz <= f.front()) { binRow[(size_t) k] = 0; binFrac[(size_t) k] = 0; continue; }
            if (hz >= f.back()) { binRow[(size_t) k] = h - 1; binFrac[(size_t) k] = 0; continue; }
            int r = (int) (std::upper_bound (f.begin(), f.end(), hz) - f.begin()) - 1;
            r = std::clamp (r, 0, h - 2);
            binRow[(size_t) k] = r;
            binFrac[(size_t) k] = (float) (std::log (hz / f[(size_t) r]) / std::log (f[(size_t) r + 1] / f[(size_t) r]));
        }
    }
    accL.assign ((size_t) N, 0.0f); accR.assign ((size_t) N, 0.0f);
    readyL.assign ((size_t) hop, 0.0f); readyR.assign ((size_t) hop, 0.0f);
    bufL.assign ((size_t) N, {}); bufR.assign ((size_t) N, {});
    binsValid = true;
}

void StreamingImageFilter::seek (int s)
{
    if (! binsValid) prepareBins();
    std::fill (accL.begin(), accL.end(), 0.0f);
    std::fill (accR.begin(), accR.end(), 0.0f);
    outPos = std::max (0, s);
    base = outPos - (fftSize - hop);
    readyCount = readyRead = 0;
    for (int i = 0; i < fftSize / hop - 1; ++i) step (false);   // warm up: frames that overlap the first output
}

float StreamingImageFilter::gainAt (const std::vector<float>& g, double col, int k) const
{
    const int w = pic->w, h = pic->h;
    int c0 = (int) std::floor (col);
    float fc = (float) (col - c0);
    if (c0 < 0) { c0 = 0; fc = 0; }
    if (c0 >= w - 1) { c0 = w - 1; fc = 0; }
    const int c1 = std::min (c0 + 1, w - 1);
    const int r0 = binRow[(size_t) k], r1 = std::min (r0 + 1, h - 1);
    const float fr = binFrac[(size_t) k];
    auto at = [&] (int c, int r) { return g[(size_t) c * (size_t) h + (size_t) r]; };
    const float a = at (c0, r0) + (at (c0, r1) - at (c0, r0)) * fr;
    const float b = at (c1, r0) + (at (c1, r1) - at (c1, r0)) * fr;
    return a + (b - a) * fc;
}

void StreamingImageFilter::step (bool emit)
{
    const int N = fftSize;
    if (! binsValid) prepareBins();
    const bool stereoIn = srcR != nullptr;

    if (pic && pic->w > 0 && pic->h > 0 && length > 0)
    {
        bool any = false;
        for (int n = 0; n < N; ++n)
        {
            const int s = base + n;
            const bool inside = s >= 0 && s < length;
            const double l = inside ? srcL[s] : 0.0;
            const double r = inside && stereoIn ? srcR[s] : l;
            any |= inside;
            bufL[(size_t) n] = l * window[(size_t) n];
            bufR[(size_t) n] = r * window[(size_t) n];
        }
        if (any)
        {
            fft (bufL);
            if (stereoIn) fft (bufR); else bufR = bufL;
            const double col = (base + N * 0.5) / length * pic->w - 0.5;
            for (int k = 0; k <= N / 2; ++k)
            {
                const float gl = gainAt (pic->gainL, col, k), gr = gainAt (pic->gainR, col, k);
                bufL[(size_t) k] *= gl; bufR[(size_t) k] *= gr;
                if (k > 0 && k < N / 2) { bufL[(size_t) (N - k)] *= gl; bufR[(size_t) (N - k)] *= gr; }
            }
            fft (bufL, true); fft (bufR, true);
            // sqrt-Hann analysis x synthesis = Hann; Hann at 75 % overlap sums to 2
            for (int n = 0; n < N; ++n)
            {
                const float w = window[(size_t) n] * 0.5f;
                accL[(size_t) n] += (float) bufL[(size_t) n].real() * w;
                accR[(size_t) n] += (float) bufR[(size_t) n].real() * w;
            }
        }
    }

    if (emit)
    {
        std::copy (accL.begin(), accL.begin() + hop, readyL.begin());
        std::copy (accR.begin(), accR.begin() + hop, readyR.begin());
        readyCount = hop; readyRead = 0;
    }
    std::move (accL.begin() + hop, accL.end(), accL.begin());
    std::move (accR.begin() + hop, accR.end(), accR.begin());
    std::fill (accL.end() - hop, accL.end(), 0.0f);
    std::fill (accR.end() - hop, accR.end(), 0.0f);
    base += hop;
}

void StreamingImageFilter::process (float* outL, float* outR, int n)
{
    const int fadeLen = std::max (1, (int) (0.025 * sr));
    for (int i = 0; i < n; ++i)
    {
        if (outPos >= length) { outL[i] = outR[i] = 0.0f; continue; }
        if (readyRead >= readyCount) step (true);
        float g = outPos < fadeLen ? (float) outPos / fadeLen : 1.0f;
        outL[i] = readyL[(size_t) readyRead] * g;
        outR[i] = readyR[(size_t) readyRead] * g;
        ++readyRead;
        ++outPos;
    }
}

void renderImageFilter (std::shared_ptr<const FilterPicture> pic, const float* left, const float* right,
                        int length, double sampleRate, std::vector<float>& outL, std::vector<float>& outR)
{
    outL.assign ((size_t) std::max (0, length), 0.0f);
    outR.assign ((size_t) std::max (0, length), 0.0f);
    if (! pic || length <= 0) return;
    StreamingImageFilter f;
    f.setPicture (pic);
    f.setSource (left, right, length, sampleRate);
    const int block = 8192;
    for (int i = 0; i < length; i += block)
        f.process (outL.data() + i, outR.data() + i, std::min (block, length - i));
}

} // namespace ps
