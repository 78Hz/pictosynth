#include "ImageSynth.h"
#include <cmath>
#include <algorithm>

namespace ps {

std::shared_ptr<Score> Score::build (const Canvas& c, const Tuning& t, const TimeBase& tb,
                                     std::shared_ptr<const Instrument> instrument,
                                     const std::vector<float>* rowGain)
{
    auto s = std::make_shared<Score>();
    s->w = c.width(); s->h = c.height();
    c.compositeColumns (s->ampL, s->ampR);
    s->freqs.resize ((size_t) s->h);
    for (int r = 0; r < s->h; ++r) s->freqs[(size_t) r] = t.frequencyForRow (r);
    s->rowGain.assign ((size_t) s->h, 1.0f);
    if (rowGain && (int) rowGain->size() == s->h) s->rowGain = *rowGain;
    s->instrument = instrument ? instrument : std::make_shared<Instrument>();
    s->table = s->instrument->table ? s->instrument->table : std::make_shared<Wavetable>();
    s->spp = tb.spp;
    s->pixelsPerBeat = std::max (1, tb.pixelsPerBeat);
    return s;
}

std::shared_ptr<Score> Score::build (const Canvas& c, const Tuning& t, const TimeBase& tb,
                                     std::shared_ptr<const Wavetable> table,
                                     const std::vector<float>* rowGain)
{
    auto inst = std::make_shared<Instrument>();
    if (table) inst->table = table;
    return build (c, t, tb, std::shared_ptr<const Instrument> (inst), rowGain);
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
        r.phB = u (rng) * range * N;
        r.phC = u (rng) * range * N;
        r.noise = (unsigned) (u (rng) * 4294967295.0) | 1u;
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
    for (auto& r : rows) { r.curL = r.curR = 0; r.rampLeft = 0; r.noteOn = false; r.env = r.envTgt = 0; r.envLeft = 0; }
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
    const double nyqLimit = std::min (0.48 * sr, 22000.0);

    const Instrument& inst = *score->instrument;
    const int attackLen = std::max (rampLen, (int) (inst.attackMs * 0.001 * sr));
    const int noteReleaseLen = std::max (rampLen, (int) (inst.releaseMs * 0.001 * sr));
    const int tailLen = noteReleaseLen + 1;

    auto renderRows = [&] (float* outL, float* outR, int seg)
    {
        if ((int) scratchL.size() < seg) { scratchL.resize ((size_t) seg); scratchR.resize ((size_t) seg); }
        for (int r = 0; r < h; ++r)
        {
            auto& st = rows[(size_t) r];
            const double f = score->freqs[(size_t) r] * pitchRatio;
            const bool silent = (st.envLeft == 0 && st.env == 0) || (st.rampLeft == 0 && st.curL == 0 && st.curR == 0);
            if (silent)
            {
                // silent row: keep oscillators turning so phases stay continuous
                const double inc = f / sr * N;
                st.phL = std::fmod (st.phL + inc * seg, N);
                st.phR = std::fmod (st.phR + inc * seg, N);
                st.age += seg;
                continue;
            }
            bool stereoOut = false;
            generate (st, f, seg, scratchL.data(), scratchR.data(), stereoOut);
            const float* gl = scratchL.data();
            const float* gr = stereoOut ? scratchR.data() : scratchL.data();
            float cl = st.curL, cr = st.curR, env = st.env;
            int ramp = st.rampLeft, envLeft = st.envLeft;
            for (int i = 0; i < seg; ++i)
            {
                if (ramp > 0)
                {
                    cl += st.stepL; cr += st.stepR;
                    if (--ramp == 0) { cl = st.tgtL; cr = st.tgtR; }
                }
                if (envLeft > 0)
                {
                    env += st.envStep;
                    if (--envLeft == 0) env = st.envTgt;
                }
                outL[i] += gl[i] * cl * env;
                outR[i] += gr[i] * cr * env;
            }
            st.curL = cl; st.curR = cr; st.rampLeft = ramp;
            st.env = env; st.envLeft = envLeft;
            if (! st.noteOn && envLeft == 0 && env == 0) { st.curL = st.curR = 0; st.rampLeft = 0; }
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
            if (pos >= end * spc + tailLen) { finished = true; break; }
            col = end;     // virtual silent column
        }

        double colEnd = (col >= end) ? end * spc + tailLen : (col + 1) * spc;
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
                const double f = score->freqs[(size_t) r] * pitchRatio;
                if (f >= nyqLimit) tl = tr = 0;
                const bool wasOn = st.noteOn, nowOn = tl > 0 || tr > 0;
                if (nowOn && ! wasOn)
                {
                    // note start: restart samples and grains, run the attack on the envelope
                    st.noteOn = true;
                    st.age = 0;
                    st.samplePos = 0;
                    if (inst.type == InstrumentType::GrainSynth) st.phL = 0;
                    if (inst.type == InstrumentType::Sampler || inst.type == InstrumentType::MultiSampler)
                        st.zone = inst.zoneForNote ((int) std::lround (69.0 + 12.0 * std::log2 (f / 440.0)));
                    st.curL = st.tgtL = tl; st.curR = st.tgtR = tr; st.rampLeft = 0;
                    st.envTgt = 1.0f; st.envStep = (1.0f - st.env) / attackLen; st.envLeft = attackLen;
                }
                else if (wasOn && ! nowOn)
                {
                    // note end: hold the brightness, release the envelope
                    st.noteOn = false;
                    st.tgtL = st.curL; st.tgtR = st.curR; st.rampLeft = 0;
                    st.envTgt = 0.0f; st.envStep = -st.env / noteReleaseLen; st.envLeft = noteReleaseLen;
                }
                else if (nowOn)
                {
                    st.tgtL = tl; st.tgtR = tr;
                    st.stepL = (tl - st.curL) / rampLen;
                    st.stepR = (tr - st.curR) / rampLen;
                    st.rampLeft = (st.stepL != 0 || st.stepR != 0) ? rampLen : 0;
                }
            }
            lastCol = col;
        }

        renderRows (L + done, R + done, seg);
        pos += seg;
        done += seg;
    }

    const float g = gain * inst.gain;
    for (int i = 0; i < n; ++i) { L[i] *= g; R[i] *= g; }
}


// ------------------------------------------------------------ generators ----
namespace {

inline float lookup (const float* tab, double ph)
{
    int i = (int) ph; float fr = (float) (ph - i);
    return tab[i] + (tab[i + 1] - tab[i]) * fr;
}

inline double wrapN (double ph)
{
    const double N = Wavetable::N;
    ph = std::fmod (ph, N);
    return ph < 0 ? ph + N : ph;
}

inline float grainWindow (GrainShape s, double x)   // x in [0, 1)
{
    switch (s)
    {
        case GrainShape::Hanning:   return (float) (0.5 - 0.5 * std::cos (2.0 * M_PI * x));
        case GrainShape::Sine:      return (float) std::sin (M_PI * x);
        case GrainShape::Cubic:     return (float) (6.75 * x * (1 - x) * (1 - x));   // peak 1 at x = 1/3
        case GrainShape::Triangle:  return (float) (1.0 - std::fabs (2.0 * x - 1.0));
        case GrainShape::Unbalanced: return (float) ((x < 0.02 ? x / 0.02 : 1.0) * std::exp (-5.0 * x));
        default: return 1.0f;
    }
}

inline float readSample (const std::vector<float>& d, double pos)
{
    const int n = (int) d.size();
    if (n == 0 || pos < 0) return 0.0f;
    int i = (int) pos;
    if (i >= n - 1) return i == n - 1 ? d[(size_t) i] : 0.0f;
    float fr = (float) (pos - i);
    return d[(size_t) i] + (d[(size_t) i + 1] - d[(size_t) i]) * fr;
}

} // namespace

void ImageSynth::generate (Row& st, double f, int seg, float* gl, float* gr, bool& stereoOut)
{
    const Instrument& I = *score->instrument;
    const double N = Wavetable::N;
    stereoOut = false;

    switch (I.type)
    {
        case InstrumentType::WaveSynth:
        default:
        {
            const float* tab = (I.table ? I.table : score->table)->tableFor (f, sr);
            const double inc = f / sr * N;
            const bool stereoPhase = phaseMode == PhaseMode::SmallStereo || phaseMode == PhaseMode::LargeStereo;
            double pl = st.phL, pr = st.phR;
            for (int i = 0; i < seg; ++i)
            {
                gl[i] = lookup (tab, pl);
                pl += inc; if (pl >= N) pl -= N;
                if (stereoPhase) { gr[i] = lookup (tab, pr); pr += inc; if (pr >= N) pr -= N; }
            }
            st.phL = pl; st.phR = stereoPhase ? pr : pl;
            stereoOut = stereoPhase;
            break;
        }

        case InstrumentType::GrainSynth:
        {
            const double inc = f / sr;                     // grain period phase, 0..1
            const double bw = std::clamp ((double) I.bandwidth, 0.02, 1.0);
            const double sweepLen = std::max (1.0, I.sweepMs * 0.001 * sr);
            double p = st.phL / N;
            const float* tab = nullptr;
            double ratio = I.formant;
            for (int i = 0; i < seg; ++i)
            {
                if ((i & 63) == 0)
                {
                    double oct = I.sweepOctaves * std::max (0.0, 1.0 - (double) (st.age + i) / sweepLen);
                    ratio = std::max (0.05, (double) I.formant * std::pow (2.0, oct));
                    tab = I.table->tableFor (f * ratio, sr);
                }
                float v = 0.0f;
                if (p < bw)
                {
                    double c = p * ratio;
                    v = lookup (tab, (c - std::floor (c)) * N) * grainWindow (I.grainShape, p / bw);
                }
                gl[i] = v;
                p += inc; if (p >= 1.0) p -= 1.0;
            }
            st.phL = p * N;
            break;
        }

        case InstrumentType::MultiWave:
        {
            double fr[3], inc[3];
            const float* tab[3];
            for (int k = 0; k < 3; ++k)
            {
                const auto& o = I.osc[(size_t) k];
                fr[k] = f * o.ratio * std::pow (2.0, o.detuneCents / 1200.0);
                inc[k] = fr[k] / sr * N;
                tab[k] = (o.table ? o.table : score->table)->tableFor (fr[k], sr);
            }
            const float la = I.osc[0].level, lb = I.osc[1].level, lc = I.osc[2].level;
            const float amt = std::clamp (I.modAmount, 0.0f, 1.0f);
            const double pmDepth = amt * 6.0 / (2.0 * M_PI) * N;      // phase-modulation index up to 6 rad
            const double abLen = std::max (1.0, I.abAttackMs * 0.001 * sr);
            double pa = st.phL, pb = st.phB, pc = st.phC;
            for (int i = 0; i < seg; ++i)
            {
                float a = lookup (tab[0], pa), b = 0, c = 0, out = 0;
                switch (I.mwMode)
                {
                    case MultiWaveMode::Parallel:
                    default:
                        out = la * a + lb * lookup (tab[1], pb) + lc * lookup (tab[2], pc);
                        break;
                    case MultiWaveMode::FM:
                        b = lookup (tab[1], wrapN (pb + pmDepth * la * a));
                        out = lb * b + lc * lookup (tab[2], pc);
                        break;
                    case MultiWaveMode::FMChain:
                        b = lookup (tab[1], wrapN (pb + pmDepth * la * a));
                        c = lookup (tab[2], wrapN (pc + pmDepth * lb * b));
                        out = std::max (lc, 0.05f) * c;
                        break;
                    case MultiWaveMode::PhaseDistortion:
                    {
                        // Casio-style: compress the first half of the cycle, stretch the second
                        const double d = 0.5 * (1.0 - amt * 0.96);
                        double x = pa / N;
                        double y = x < d ? x * (0.5 / d) : 0.5 + (x - d) * (0.5 / (1.0 - d));
                        out = la * lookup (tab[0], y * N) + lb * lookup (tab[1], pb) + lc * lookup (tab[2], pc);
                        break;
                    }
                    case MultiWaveMode::WaveShaper:
                    {
                        const float drive = 1.0f + amt * 12.0f;
                        float x = la * a + lb * lookup (tab[1], pb);
                        out = std::tanh (drive * x) / std::tanh (drive) + lc * lookup (tab[2], pc);
                        break;
                    }
                    case MultiWaveMode::PulseWidth:
                    {
                        const double w = 0.5 * (1.0 - amt * 0.95);
                        out = la * 0.5f * (a - lookup (tab[0], wrapN (pa + w * N))) + lb * lookup (tab[1], pb) + lc * lookup (tab[2], pc);
                        break;
                    }
                    case MultiWaveMode::Fuzzy:
                    {
                        st.noise = st.noise * 1664525u + 1013904223u;
                        float nz = (float) (st.noise >> 8) / 16777216.0f * 2.0f - 1.0f;
                        st.fuzz += 0.02f * (nz - st.fuzz);     // smoothed random amplitude
                        out = (la * a + lb * lookup (tab[1], pb) + lc * lookup (tab[2], pc)) * (1.0f - amt * 0.9f * std::fabs (st.fuzz) * 3.0f);
                        break;
                    }
                    case MultiWaveMode::ABAttackCSustain:
                    {
                        double t = (double) (st.age + i) / abLen;           // 0..1 attack, then crossfade over 30%
                        float x = (float) std::clamp ((t - 1.0) / 0.3, 0.0, 1.0);
                        out = (1.0f - x) * (la * a + lb * lookup (tab[1], pb)) + x * lc * lookup (tab[2], pc);
                        break;
                    }
                }
                gl[i] = out;
                pa += inc[0]; if (pa >= N) pa -= N;
                pb += inc[1]; if (pb >= N) pb -= N;
                pc += inc[2]; if (pc >= N) pc -= N;
            }
            st.phL = st.phR = pa; st.phB = pb; st.phC = pc;
            break;
        }

        case InstrumentType::Sampler:
        case InstrumentType::MultiSampler:
        {
            const SampleData* S = (st.zone >= 0 && st.zone < (int) I.zones.size()) ? I.zones[(size_t) st.zone].sample.get() : nullptr;
            if (! S || S->length() < 2) { std::fill (gl, gl + seg, 0.0f); break; }
            const double rootHz = 440.0 * std::pow (2.0, (I.zones[(size_t) st.zone].rootNote - 69) / 12.0);
            const double rate = f / rootHz * S->sampleRate / sr;
            const int len = S->length();
            const bool stereo = S->isStereo();
            // loop region
            int ls = 0, le = len; bool looping = false; int xf = 0;
            switch (I.loopMode)
            {
                case LoopMode::Normal: looping = true; break;
                case LoopMode::Natural:
                    if (S->loopStart >= 0 && S->loopEnd > S->loopStart + 1 && S->loopEnd <= len) { ls = S->loopStart; le = S->loopEnd; looping = true; }
                    break;
                case LoopMode::Crossfaded:
                    xf = std::min ((int) (I.crossfadeMs * 0.001 * S->sampleRate), len / 2);
                    ls = xf; looping = xf > 0;
                    break;
                default: break;
            }
            double pos = st.samplePos;
            for (int i = 0; i < seg; ++i)
            {
                float l = 0, r = 0;
                if (pos < le || ! looping)
                {
                    l = readSample (S->left, pos);
                    r = stereo ? readSample (S->right, pos) : l;
                    if (xf > 0 && pos >= le - xf)
                    {
                        float t = (float) ((pos - (le - xf)) / xf);
                        double other = pos - (le - xf);
                        l = l * (1 - t) + readSample (S->left, other) * t;
                        r = r * (1 - t) + (stereo ? readSample (S->right, other) : readSample (S->left, other)) * t;
                    }
                }
                gl[i] = l; gr[i] = r;
                pos += rate;
                if (looping && pos >= le) pos -= (le - ls);
            }
            st.samplePos = pos;
            stereoOut = stereo;
            break;
        }
    }
    st.age += seg;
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
