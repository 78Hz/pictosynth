#include "ImageSynth.h"
#include <cmath>
#include <algorithm>

namespace ps {

std::shared_ptr<Score> Score::build (const Canvas& c, const Tuning& t, const TimeBase& tb,
                                     std::shared_ptr<const Wavetable> table,
                                     const std::vector<float>* rowGain)
{
    auto s = std::make_shared<Score>();
    s->w = c.width(); s->h = c.height();
    c.compositeColumns (s->ampL, s->ampR);
    s->freqs.resize ((size_t) s->h);
    for (int r = 0; r < s->h; ++r) s->freqs[(size_t) r] = t.frequencyForRow (r);
    s->rowGain.assign ((size_t) s->h, 1.0f);
    if (rowGain && (int) rowGain->size() == s->h) s->rowGain = *rowGain;
    s->table = table ? table : std::make_shared<Wavetable>();
    s->spp = tb.spp;
    s->pixelsPerBeat = std::max (1, tb.pixelsPerBeat);
    return s;
}

void ImageSynth::prepare (double sampleRate)
{
    sr = sampleRate;
    resetRows();
}

double ImageSynth::samplesPerColumn() const
{
    const double spp = sppOverride > 0 ? sppOverride : (score ? score->spp : 689.0625);
    return spp * sr / 44100.0;
}

void ImageSynth::resetRows()
{
    rng.seed (seed);
    const int h = score ? score->h : 0;
    rows.assign ((size_t) h, Row{});
    std::uniform_real_distribution<double> u (0.0, 1.0);
    const double N = Wavetable::N;
    for (auto& r : rows)
    {
        double range = 0;
        switch (phaseMode)
        {
            case PhaseMode::None: range = 0; break;
            case PhaseMode::SmallMono: case PhaseMode::SmallStereo: range = 0.25; break;
            case PhaseMode::LargeMono: case PhaseMode::LargeStereo: range = 1.0; break;
        }
        r.phL = u (rng) * range * N;
        bool stereo = phaseMode == PhaseMode::SmallStereo || phaseMode == PhaseMode::LargeStereo;
        r.phR = stereo ? u (rng) * range * N : r.phL;
    }
    lastCol = -2;
}

void ImageSynth::setScore (std::shared_ptr<const Score> s)
{
    const bool reshape = ! score || ! s || s->h != score->h;
    score = std::move (s);
    if (reshape) resetRows();
    else lastCol = -2;      // re-read targets for the current column (live edits)
    if (score)
        endCol = endCol < 0 || endCol > score->w ? -1 : endCol;
}

void ImageSynth::setRange (int s, int e, bool lp)
{
    startCol = std::max (0, s);
    endCol = e;
    loop = lp;
}

void ImageSynth::setPositionColumns (double col)
{
    pos = std::max (0.0, col) * samplesPerColumn();
    finished = false;
    releasing = releaseApplied = false;
    lastCol = -2;
    for (auto& r : rows) { r.curL = r.curR = 0; r.rampLeft = 0; }
}

void ImageSynth::release (float ms)
{
    if (finished || releasing) return;
    releasing = true;
    releaseApplied = false;
    releaseLen = std::max (1, (int) (ms * 0.001 * sr));
}

double ImageSynth::getPositionColumns() const
{
    double spc = samplesPerColumn();
    return spc > 0 ? pos / spc : 0;
}

void ImageSynth::process (float* L, float* R, int n)
{
    std::fill (L, L + n, 0.0f);
    std::fill (R, R + n, 0.0f);
    if (! score || finished || score->w == 0 || score->h == 0) return;
    if ((int) rows.size() != score->h) resetRows();

    const int h = score->h;
    const double spc = samplesPerColumn();
    const int end = (endCol < 0 || endCol > score->w) ? score->w : endCol;
    const int start = std::min (startCol, std::max (0, end - 1));
    const int rampLen = std::max (1, (int) (rampMs * 0.001 * sr));
    const double N = Wavetable::N;
    const bool stereoPhase = phaseMode == PhaseMode::SmallStereo || phaseMode == PhaseMode::LargeStereo;
    const double nyqLimit = std::min (0.48 * sr, 22000.0);

    auto renderRows = [&] (float* outL, float* outR, int seg)
    {
        for (int r = 0; r < h; ++r)
        {
            auto& st = rows[(size_t) r];
            const double f = score->freqs[(size_t) r] * pitchRatio;
            const double inc = f / sr * N;
            if (st.rampLeft == 0 && st.curL == 0 && st.curR == 0)
            {
                st.phL = std::fmod (st.phL + inc * seg, N);
                st.phR = std::fmod (st.phR + inc * seg, N);
                continue;
            }
            const float* tab = score->table->tableFor (f, sr);
            double pl = st.phL, pr = st.phR;
            float cl = st.curL, cr = st.curR;
            int ramp = st.rampLeft;
            for (int i = 0; i < seg; ++i)
            {
                if (ramp > 0)
                {
                    cl += st.stepL; cr += st.stepR;
                    if (--ramp == 0) { cl = st.tgtL; cr = st.tgtR; }
                }
                int il = (int) pl; float fl = (float) (pl - il);
                float sl = tab[il] + (tab[il + 1] - tab[il]) * fl;
                float sr_;
                if (stereoPhase)
                {
                    int ir = (int) pr; float fr = (float) (pr - ir);
                    sr_ = tab[ir] + (tab[ir + 1] - tab[ir]) * fr;
                    pr += inc; if (pr >= N) pr -= N;
                }
                else sr_ = sl;
                outL[i] += sl * cl;
                outR[i] += sr_ * cr;
                pl += inc; if (pl >= N) pl -= N;
            }
            st.phL = pl; st.phR = stereoPhase ? pr : pl;
            st.curL = cl; st.curR = cr; st.rampLeft = ramp;
        }
    };

    int done = 0;
    while (done < n)
    {
        if (releasing)
        {
            if (! releaseApplied)
            {
                for (auto& st : rows)
                {
                    st.tgtL = st.tgtR = 0;
                    st.stepL = -st.curL / releaseLen;
                    st.stepR = -st.curR / releaseLen;
                    st.rampLeft = (st.curL != 0 || st.curR != 0) ? releaseLen : 0;
                }
                releaseApplied = true;
                releaseLeft = releaseLen;
            }
            int seg = std::min (n - done, releaseLeft);
            renderRows (L + done, R + done, seg);
            releaseLeft -= seg; done += seg; pos += seg;
            if (releaseLeft <= 0) { finished = true; break; }
            continue;
        }

        int col = (int) std::floor (pos / spc);
        if (col >= end)
        {
            if (loop)
            {
                pos = start * spc;
                continue;
            }
            // end of picture: one ramp of silence after the last column, then stop
            if (pos >= end * spc + rampLen) { finished = true; break; }
            col = end;     // virtual silent column
        }

        double colEnd = (col >= end) ? end * spc + rampLen : (col + 1) * spc;
        int seg = std::min (n - done, std::max (1, (int) std::ceil (colEnd - pos)));

        if (col != lastCol)
        {
            for (int r = 0; r < h; ++r)
            {
                auto& st = rows[(size_t) r];
                float tl = 0, tr = 0;
                if (col < end)
                {
                    size_t i = (size_t) col * (size_t) h + (size_t) r;
                    float g = score->rowGain[(size_t) r];
                    tl = score->ampL[i] * g; tr = score->ampR[i] * g;
                }
                if (score->freqs[(size_t) r] * pitchRatio >= nyqLimit) tl = tr = 0;
                st.tgtL = tl; st.tgtR = tr;
                st.stepL = (tl - st.curL) / rampLen;
                st.stepR = (tr - st.curR) / rampLen;
                st.rampLeft = (st.stepL != 0 || st.stepR != 0) ? rampLen : 0;
            }
            lastCol = col;
        }

        renderRows (L + done, R + done, seg);
        pos += seg;
        done += seg;
    }

    for (int i = 0; i < n; ++i) { L[i] *= gain; R[i] *= gain; }
}

void renderScore (std::shared_ptr<const Score> score, double sampleRate, PhaseMode phase,
                  float gain, float rampMs, std::vector<float>& left, std::vector<float>& right,
                  int startColumn, int endColumn, int loops)
{
    left.clear(); right.clear();
    if (! score) return;
    ImageSynth s;
    s.phaseMode = phase; s.gain = gain; s.rampMs = rampMs;
    s.setScore (score);
    s.prepare (sampleRate);
    int end = endColumn < 0 ? score->w : std::min (endColumn, score->w);
    loops = std::max (1, loops);
    const double spc = score->spp * sampleRate / 44100.0;
    const size_t total = (size_t) std::ceil ((end - startColumn) * spc * loops);
    s.setRange (startColumn, end, loops > 1);
    s.setPositionColumns (startColumn);
    left.assign (total, 0.0f); right.assign (total, 0.0f);
    const int block = 4096;
    for (size_t done = 0; done < total; done += block)
    {
        int n = (int) std::min<size_t> (block, total - done);
        s.process (left.data() + done, right.data() + done, n);
    }
    // release tail: let the last column ramp down instead of cutting
    s.setRange (startColumn, end, false);
    std::vector<float> l (block), r (block);
    while (! s.isFinished())
    {
        s.process (l.data(), r.data(), block);
        left.insert (left.end(), l.begin(), l.end());
        right.insert (right.end(), r.begin(), r.end());
    }
    size_t last = left.size();
    while (last > total && left[last - 1] == 0.0f && right[last - 1] == 0.0f) --last;
    left.resize (last); right.resize (last);
}

float normaliseTo (std::vector<float>& left, std::vector<float>& right, float peak)
{
    float m = 0;
    for (float v : left) m = std::max (m, std::fabs (v));
    for (float v : right) m = std::max (m, std::fabs (v));
    if (m < 1e-9f) return 1.0f;
    float g = peak / m;
    for (auto& v : left) v *= g;
    for (auto& v : right) v *= g;
    return g;
}

} // namespace ps
