// Headless tests for the Pictosynth core. Build: see CMakeLists (target core_tests).
#include "../src/core/Tuning.h"
#include "../src/core/Canvas.h"
#include "../src/core/ImageSynth.h"
#include "../src/core/Analyzer.h"
#include "../src/core/Processes.h"
#include "../src/core/Painter.h"
#include "../src/core/FFT.h"
#include "../src/core/ImageFilter.h"
#include <cstdio>
#include <cmath>
#include <vector>
#include <string>
#include <random>

using namespace ps;

static int failures = 0, checks = 0;
#define CHECK(cond, ...) do { ++checks; if (!(cond)) { ++failures; std::printf ("FAIL %s:%d: ", __FILE__, __LINE__); std::printf (__VA_ARGS__); std::printf ("\n"); } } while (0)
static bool near (double a, double b, double tol) { return std::fabs (a - b) <= tol; }

// Peak frequency of a signal segment (Hann + zero padding + parabolic interpolation)
static double peakHz (const std::vector<float>& x, size_t start, size_t len, double sr, double* peakAmp = nullptr)
{
    size_t n = 1; while (n < len * 4) n <<= 1;
    std::vector<std::complex<double>> b (n);
    double ws = 0;
    for (size_t i = 0; i < len; ++i)
    {
        double w = 0.5 - 0.5 * std::cos (2 * M_PI * i / (len - 1));
        ws += w;
        b[i] = (start + i < x.size() ? x[start + i] : 0.0) * w;
    }
    fft (b);
    size_t best = 1; double bm = 0;
    for (size_t k = 1; k < n / 2; ++k) if (std::abs (b[k]) > bm) { bm = std::abs (b[k]); best = k; }
    double a = std::abs (b[best - 1]), c = std::abs (b[best + 1]);
    double d = 0.5 * (a - c) / (a - 2 * bm + c);
    if (peakAmp) *peakAmp = 2 * bm / ws;
    return (best + d) * sr / n;
}

static double rms (const std::vector<float>& x, size_t a, size_t b)
{
    double s = 0; for (size_t i = a; i < b && i < x.size(); ++i) s += x[i] * x[i];
    return std::sqrt (s / std::max<size_t> (1, b - a));
}

static void testTuning()
{
    Tuning t;  // semitones, A2 = 220, bottom row 2 octaves below
    CHECK (near (t.frequencyForRow (0), 55.0, 1e-9), "row0 = %f", t.frequencyForRow (0));
    CHECK (near (t.frequencyForRow (24), 220.0, 1e-9), "row24 = %f", t.frequencyForRow (24));
    CHECK (near (t.frequencyForRow (36), 440.0, 1e-9), "row36");
    CHECK (t.rowForFrequency (440.0) == 36, "rowFor 440 = %d", t.rowForFrequency (440.0));
    CHECK (t.rowForFrequency (450.0) == 36, "rowFor 450");

    const struct { TuningType ty; int steps; } eq[] = {
        { TuningType::WholeTones, 6 }, { TuningType::Quartertones, 24 }, { TuningType::Micro8, 48 },
        { TuningType::Micro12, 72 }, { TuningType::Micro16, 96 }, { TuningType::Micro32, 192 }, { TuningType::Micro50, 300 } };
    for (auto& e : eq)
    {
        t.setType (e.ty);
        CHECK (t.stepsPerOctave() == e.steps, "%s steps %d", Tuning::typeName (e.ty), t.stepsPerOctave());
        CHECK (near (t.frequencyForRow (e.steps), 110.0, 1e-9), "%s octave", Tuning::typeName (e.ty));
    }
    t.setType (TuningType::MajorScale);
    CHECK (near (t.frequencyForRow (0), 55.0, 1e-9) && near (t.frequencyForRow (14), 220.0, 1e-9), "major octaves");
    CHECK (near (t.frequencyForRow (2), 55.0 * std::pow (2, 4 / 12.0), 1e-9), "major third");

    t.setType (TuningType::Exponential);
    CHECK (near (t.frequencyForRow (0), 55.0, 1e-9) && near (t.frequencyForRow (2), 165.0, 1e-9), "exp harmonics");
    CHECK (t.rowForFrequency (220.0) == 3, "exp rowFor");

    Scale s; std::string err;
    const char* scl = "! test.scl\n!\nJust 5\n 5\n!\n 9/8\n 5/4\n 701.955\n 5/3\n 2/1\n";
    CHECK (Tuning::parseScl (scl, s, err), "parse scl: %s", err.c_str());
    CHECK (s.size() == 5 && near (s.period, 2.0, 1e-9) && near (s.ratios[3], 1.5, 1e-4), "scl content");
    Scale s2; CHECK (Tuning::parseScl (Tuning::toScl (s), s2, err) && s2.size() == 5 && near (s2.ratios[2], 1.25, 1e-6), "scl roundtrip");
    t.setCustomScale (s);
    CHECK (near (t.frequencyForRow (5), 110.0, 1e-9) && near (t.frequencyForRow (7), 137.5, 1e-9), "custom map");
    CHECK (! Tuning::parseScl ("x\n0\n", s, err), "rejects 0 notes");

    double c = 0;
    CHECK (Tuning::noteName (220.0, &c) == "A2" && near (c, 0, 1e-6), "A2 naming %s", Tuning::noteName (220.0).c_str());
    CHECK (Tuning::noteName (261.6256) == "C3", "middle C = C3");
}

static void testSynthesis()
{
    const double sr = 44100;
    Canvas cv (64, 72, true);
    Tuning t; TimeBase tb; tb.spp = 1000;
    // full-width line at 440 Hz (row 36), red only = hard left
    int y = cv.rowToY (36);
    for (int x = 0; x < 64; ++x) { cv.active().r.at (x, y) = 1.0f; cv.active().g.at (x, y) = 0.0f; }
    auto score = Score::build (cv, t, tb, std::make_shared<Wavetable>());
    std::vector<float> L, R;
    renderScore (score, sr, PhaseMode::None, 1.0f, 4.0f, L, R);
    CHECK (L.size() >= 64000 && L.size() < 64000 + 2000, "duration %zu", L.size());
    double amp = 0;
    double f = peakHz (L, 8000, 32768, sr, &amp);
    CHECK (near (f, 440.0, 0.5), "peak %f", f);
    CHECK (near (amp, 1.0, 0.05), "amplitude %f", amp);
    CHECK (rms (R, 0, R.size()) < 1e-6, "right silent (pan) %g", rms (R, 0, R.size()));

    // sample-rate independence: same duration at 96 kHz
    renderScore (score, 96000, PhaseMode::None, 1.0f, 4.0f, L, R);
    CHECK (near (L.size() / 96000.0, 64000 / 44100.0, 0.02), "96k duration %f", L.size() / 96000.0);
    CHECK (near (peakHz (L, 10000, 65536, 96000), 440.0, 0.5), "96k pitch");

    // time placement: a note only in columns 32..47 sounds only there
    Canvas c2 (64, 72, false);
    for (int x = 32; x < 48; ++x) c2.active().r.at (x, c2.rowToY (24)) = c2.active().g.at (x, c2.rowToY (24)) = 0.5f;
    auto s2 = Score::build (c2, t, tb, std::make_shared<Wavetable>());
    renderScore (s2, sr, PhaseMode::LargeMono, 1.0f, 4.0f, L, R);
    double before = rms (L, 0, 31000), during = rms (L, 33000, 47000), after = rms (L, 49000, 63000);
    CHECK (before < 1e-4 && after < 1e-4 && near (during, 0.5 / std::sqrt (2.0), 0.02),
           "timing %g %g %g", before, during, after);
    CHECK (near (peakHz (L, 33000, 12000, sr), 220.0, 1.0), "220 in note");

    // stereo vs mono pan: yellow (r = g) is centred
    double lr = rms (L, 33000, 47000), rr = rms (R, 33000, 47000);
    CHECK (near (lr, rr, 1e-3), "centred");

    // Band limiting: a saw at a high row must not alias -> energy above nyquist folded is small
    Canvas c3 (16, 128, false);
    for (int x = 0; x < 16; ++x) c3.active().r.at (x, c3.rowToY (96)) = 1.0f;   // 55 * 2^8 = 14080 Hz
    auto s3 = Score::build (c3, t, tb, std::make_shared<Wavetable> (Wavetable::preset (Wavetable::Preset::Saw)));
    renderScore (s3, sr, PhaseMode::None, 1.0f, 4.0f, L, R);
    CHECK (near (peakHz (L, 2000, 8192, sr), 14080.0, 3.0), "high note pitch");

    // live loop range keeps running
    ImageSynth live; live.setScore (s2); live.prepare (sr); live.setRange (32, 48, true); live.setPositionColumns (32);
    std::vector<float> a (512), b (512);
    for (int i = 0; i < 400; ++i) live.process (a.data(), b.data(), 512);
    double pos = live.getPositionColumns();
    CHECK (! live.isFinished() && pos >= 32 && pos < 48, "loop position %f", pos);
}

static void testAnalysis()
{
    const double sr = 44100;
    const int n = (int) (2.0 * sr);
    std::vector<float> x ((size_t) n);
    for (int i = 0; i < n; ++i)
        x[(size_t) i] = (float) (0.5 * std::sin (2 * M_PI * 220.0 * i / sr) + (i > n / 2 ? 0.25 * std::sin (2 * M_PI * 660.0 * i / sr) : 0.0));
    Canvas cv (128, 72, false);
    Tuning t; TimeBase tb;
    AnalyzeSettings st;
    analyzeToCanvas (x.data(), x.data(), n, sr, t, tb, cv, st);
    CHECK (near (tb.secondsForWidth (128), 2.0, 1e-6), "fit duration %f", tb.secondsForWidth (128));
    int row220 = t.rowForFrequency (220), row660 = t.rowForFrequency (660);
    float v220 = cv.active().r.at (32, cv.rowToY (row220));
    float v660early = cv.active().r.at (32, cv.rowToY (row660));
    float v660late = cv.active().r.at (100, cv.rowToY (row660));
    CHECK (near (v220, 0.5, 0.05), "220 brightness %f", v220);
    CHECK (v660early < 0.02 && near (v660late, 0.25, 0.05), "660 timing %f %f", v660early, v660late);
    float stray = cv.active().r.at (32, cv.rowToY (row220 + 6));
    CHECK (stray < 0.02, "leakage %f", stray);

    // resynthesis has the right pitch
    auto score = Score::build (cv, t, tb, std::make_shared<Wavetable>());
    std::vector<float> L, R;
    renderScore (score, sr, PhaseMode::LargeMono, 1.0f, 4.0f, L, R);
    CHECK (near (peakHz (L, 10000, 16384, sr), 220.0, 1.0), "resynth pitch");
    CHECK (near ((double) L.size() / sr, 2.0, 0.05), "resynth length");
}

static void testProcesses()
{
    Tuning t;
    Canvas cv (16, 72, false);
    auto& L = cv.active();
    int y = cv.rowToY (24);
    L.r.at (3, y) = L.g.at (3, y) = 1.0f;
    ProcessContext ctx; ctx.tuning = &t; ctx.gridX = 4; ctx.canvasHeight = 72;
    Rect all { 0, 0, 16, 72 };

    applyProcess (L, all, Process::ReverseTime, ctx);
    CHECK (L.r.at (12, y) == 1.0f && L.r.at (3, y) == 0.0f, "reverse");
    applyProcess (L, all, Process::OctaveUp, ctx);
    CHECK (L.r.at (12, cv.rowToY (36)) == 1.0f && L.r.at (12, y) == 0.0f, "octave up");
    applyProcess (L, all, Process::FifthDown, ctx);
    CHECK (L.r.at (12, cv.rowToY (29)) == 1.0f, "fifth down");
    applyProcess (L, all, Process::Echo, ctx);
    CHECK (near (L.r.at (12 + 4 - 4, cv.rowToY (29)), 1.0, 1e-6), "echo keeps source");
    applyProcess (L, all, Process::AddHarmonics, ctx);
    CHECK (near (L.r.at (12, cv.rowToY (41)), 0.5, 1e-6), "2nd harmonic one octave up %f", L.r.at (12, cv.rowToY (41)));
    clearRect (L, all);

    L.r.at (0, y) = L.g.at (0, y) = 0.8f;
    applyProcess (L, all, Process::HarmonicMaximum, ctx);
    CHECK (L.r.at (15, y) == 0.8f, "harmonic maximum");
    applyProcess (L, all, Process::Pulse, ctx);
    CHECK (L.r.at (5, y) == 0.0f && L.r.at (9, y) == 0.8f, "pulse");
    clearRect (L, all);

    // Fit to C major (key 0): C#3 row moves to a neighbour that is in the scale
    Tuning ts; ts.masterHz = 261.6256; // C3
    int rowCs = ts.rowForFrequency (277.18);
    L.r.at (2, cv.rowToY (rowCs)) = L.g.at (2, cv.rowToY (rowCs)) = 1.0f;
    fitToScale (L, all, ts, { 0, 2, 4, 5, 7, 9, 11 }, 0, true);
    CHECK (L.r.at (2, cv.rowToY (rowCs)) == 0.0f &&
           (L.r.at (2, cv.rowToY (rowCs - 1)) == 1.0f || L.r.at (2, cv.rowToY (rowCs + 1)) == 1.0f), "fit to scale");

    // transfer modes
    CHECK (transfer (0.5f, 1.0f, 1.0f, TransferMode::Maximum) == 1.0f, "max");
    CHECK (near (transfer (0.5f, 0.2f, 1.0f, TransferMode::Minimum), 0.2, 1e-6), "min");
    CHECK (transfer (0.5f, 1.0f, 1.0f, TransferMode::Erase) == 0.0f, "erase");
    CHECK (near (transfer (0.5f, 0.5f, 1.0f, TransferMode::Multiply), 0.25, 1e-6), "multiply");
}

static void testPainter()
{
    Tuning t;
    Canvas cv (64, 72, true);
    Painter p;
    BrushSettings b; b.type = BrushType::Pen; b.width = 1; b.height = 1; b.red = 1.0f; b.green = 0.0f;
    p.begin (cv, 0, t, b, 10.5, 20.5);
    p.drag (20.5, 20.5);
    p.end();
    bool ok = true;
    for (int x = 10; x <= 20; ++x) ok &= cv.layers[0].r.at (x, 20) == 1.0f && cv.layers[0].g.at (x, 20) == 0.0f;
    CHECK (ok, "pen line");
    CHECK (cv.layers[0].r.at (25, 20) == 0.0f, "pen bounded");

    BrushSettings h; h.type = BrushType::Harmonics; h.width = 1; h.mode = BrushMode::Dot;
    int y0 = cv.rowToY (12);
    p.begin (cv, 0, t, h, 40.5, y0 + 0.5); p.end();
    CHECK (cv.layers[0].r.at (40, y0) == 1.0f && near (cv.layers[0].r.at (40, cv.rowToY (24)), 0.6, 1e-6), "harmonics brush");
    CHECK (near (cv.layers[0].r.at (40, cv.rowToY (31)), 0.45, 1e-6), "3rd harmonic at fifth above octave");

    BrushSettings n; n.type = BrushType::Note; n.gridX = 8; n.width = 1;
    p.begin (cv, 0, t, n, 50.0, 5.5); p.end();
    CHECK (cv.layers[0].r.at (48, 5) == 1.0f && cv.layers[0].r.at (55, 5) == 1.0f && cv.layers[0].r.at (56, 5) == 0.0f, "note snaps to grid");

    BrushSettings g; g.type = BrushType::Pen; g.width = 2;
    p.begin (cv, -1, t, g, 3.0, 3.5); p.end();
    CHECK (cv.grid.at (2, 3) == 1.0f && cv.layers[0].r.at (2, 3) == 0.0f, "grid layer painting");
}

static void testVoiceFeatures()
{
    const double sr = 48000;
    Tuning t; TimeBase tb; tb.spp = 1000;
    Canvas cv (64, 72, false);
    for (int x = 0; x < 64; ++x) cv.active().r.at (x, cv.rowToY (36)) = cv.active().g.at (x, cv.rowToY (36)) = 1.0f;
    auto score = Score::build (cv, t, tb, std::make_shared<Wavetable>());

    // pitch ratio: an octave up (MIDI note transposition)
    ImageSynth s; s.phaseMode = PhaseMode::None; s.gain = 1.0f;
    s.setScore (score); s.prepare (sr); s.setRange (0, -1, false); s.pitchRatio = 2.0; s.setPositionColumns (0);
    std::vector<float> L (32768), R (32768);
    s.process (L.data(), R.data(), 32768);
    CHECK (near (peakHz (L, 2000, 16384, sr), 880.0, 1.0), "pitch ratio 2 -> 880");

    // tempo override: half the SPP = half the duration
    ImageSynth s2; s2.setScore (score); s2.prepare (sr); s2.setRange (0, -1, false); s2.sppOverride = 500; s2.setPositionColumns (0);
    int total = 0; std::vector<float> a (256), b (256);
    while (! s2.isFinished() && total < sr * 10) { s2.process (a.data(), b.data(), 256); total += 256; }
    double expected = 64 * 500.0 * sr / 44100.0;
    CHECK (std::abs (total - expected) < 512 + sr * 0.005, "spp override duration %d vs %f", total, expected);

    // release: fades out over ~20 ms and then reports finished, while looping
    ImageSynth s3; s3.phaseMode = PhaseMode::None; s3.gain = 1.0f;
    s3.setScore (score); s3.prepare (sr); s3.setRange (0, -1, true); s3.setPositionColumns (0);
    s3.process (L.data(), R.data(), 4800);
    s3.release (20.0f);
    s3.process (L.data(), R.data(), 960);   // exactly the release length
    double headRms = rms (L, 0, 100), tailRms = rms (L, 900, 960);
    CHECK (s3.isFinished() && headRms > 0.5 && tailRms < 0.05, "release fade %g -> %g finished %d", headRms, tailRms, (int) s3.isFinished());
    s3.process (L.data(), R.data(), 512);
    CHECK (rms (L, 0, 512) == 0.0, "silent after release");
}

// Energy of a signal near a frequency (Hann window, +-3 bins)
static double bandEnergy (const std::vector<float>& x, size_t start, size_t len, double sr, double hz)
{
    size_t n = 1; while (n < len) n <<= 1;
    std::vector<std::complex<double>> b (n);
    for (size_t i = 0; i < len; ++i) b[i] = (start + i < x.size() ? x[start + i] : 0.0) * (0.5 - 0.5 * std::cos (2 * M_PI * i / (len - 1)));
    fft (b);
    size_t k = (size_t) std::lround (hz * n / sr);
    double m = 0;
    for (size_t j = k - 3; j <= k + 3; ++j) m = std::max (m, std::abs (b[j]));
    return m;
}

static std::shared_ptr<SampleData> sineSample (double hz, double sr, double seconds, float amp = 0.8f)
{
    auto d = std::make_shared<SampleData>();
    d->sampleRate = sr;
    d->left.resize ((size_t) (seconds * sr));
    for (size_t i = 0; i < d->left.size(); ++i) d->left[i] = amp * (float) std::sin (2 * M_PI * hz * i / sr);
    return d;
}

static void testInstruments()
{
    const double sr = 44100;
    Tuning t; TimeBase tb; tb.spp = 1000;
    auto toneCanvas = [] (int row, int x0 = 0, int x1 = 64)
    {
        Canvas cv (64, 72, false);
        for (int x = x0; x < x1; ++x) cv.active().r.at (x, cv.rowToY (row)) = cv.active().g.at (x, cv.rowToY (row)) = 1.0f;
        return cv;
    };
    auto render = [&] (const Canvas& cv, std::shared_ptr<Instrument> inst, std::vector<float>& L, std::vector<float>& R)
    {
        auto score = Score::build (cv, t, tb, std::shared_ptr<const Instrument> (inst));
        renderScore (score, sr, PhaseMode::None, 1.0f, 4.0f, L, R);
    };
    std::vector<float> L, R;

    // GrainSynth: 220 Hz note, formant 4 -> strongest partial near 880 Hz, harmonics of 220 only
    {
        auto g = std::make_shared<Instrument>();
        g->type = InstrumentType::GrainSynth; g->formant = 4.0f; g->bandwidth = 0.6f;
        render (toneCanvas (24), g, L, R);
        double f = peakHz (L, 8000, 32768, sr);
        CHECK (near (f, 880.0, 3.0), "grain formant peak %f", f);
        CHECK (bandEnergy (L, 8000, 32768, sr, 660) > 20 * bandEnergy (L, 8000, 32768, sr, 770), "grain spectrum is harmonic (220 Hz lines)");
        // formant follows the parameter
        g->formant = 2.0f; render (toneCanvas (24), g, L, R);
        CHECK (near (peakHz (L, 8000, 32768, sr), 440.0, 3.0), "grain formant 2 -> 440");
    }

    // MultiWave
    {
        auto m = std::make_shared<Instrument>();
        m->type = InstrumentType::MultiWave;
        m->mwMode = MultiWaveMode::Parallel;
        m->osc[0].level = 0.3f; m->osc[1].level = 1.0f; m->osc[2].level = 0.0f;
        m->osc[1].table = std::make_shared<Wavetable>(); m->osc[1].ratio = 2.0f;   // B = sine an octave up
        render (toneCanvas (36), m, L, R);
        CHECK (near (peakHz (L, 8000, 32768, sr), 880.0, 2.0), "multiwave parallel: louder osc B at 200%%");
        // FM: sine carrier B at 440 modulated by A at 440 -> sidebands at 880, 1320
        m->mwMode = MultiWaveMode::FM; m->osc[0].level = 1.0f; m->osc[1].ratio = 1.0f; m->modAmount = 0.0f;
        render (toneCanvas (36), m, L, R);
        double plain880 = bandEnergy (L, 8000, 32768, sr, 880);
        m->modAmount = 0.5f;
        render (toneCanvas (36), m, L, R);
        double fm880 = bandEnergy (L, 8000, 32768, sr, 880);
        CHECK (fm880 > 50 * std::max (plain880, 1e-3), "FM creates sidebands %g vs %g", fm880, plain880);
        // every mode renders finite, non-silent audio
        bool ok = true;
        for (int mode = 0; mode < (int) MultiWaveMode::NumModes; ++mode)
        {
            m->mwMode = (MultiWaveMode) mode; m->osc[2].level = 0.7f;
            render (toneCanvas (36), m, L, R);
            double e = rms (L, 5000, 60000);
            for (float v : L) ok &= std::isfinite (v);
            if (! (e > 0.01)) { ok = false; std::printf ("  mode %s silent\n", multiWaveModeName ((MultiWaveMode) mode)); }
        }
        CHECK (ok, "all MultiWave modes produce sound");
    }

    // Sampler: a 220 Hz sine recorded with base pitch A2 (MIDI 57)
    {
        auto s = std::make_shared<Instrument>();
        s->type = InstrumentType::Sampler;
        SampleZone z; z.sample = sineSample (220.0, 48000.0, 0.5); z.rootNote = 57;
        s->zones.push_back (z);
        render (toneCanvas (36), s, L, R);           // row 36 = 440 Hz -> sample plays an octave up
        CHECK (near (peakHz (L, 1000, 8192, sr), 440.0, 2.0), "sampler pitched to row %f", peakHz (L, 1000, 8192, sr));
        // one shot: 0.5 s sample at double speed ends after ~0.25 s although the pixel is 1.45 s long
        CHECK (rms (L, 1000, 10000) > 0.3 && rms (L, 12500, 60000) < 1e-4, "one-shot sample stops at its end");
        s->loopMode = LoopMode::Normal;
        render (toneCanvas (36), s, L, R);
        CHECK (rms (L, 30000, 60000) > 0.3, "looped sample sustains");
        s->loopMode = LoopMode::Crossfaded;
        render (toneCanvas (36), s, L, R);
        CHECK (rms (L, 30000, 60000) > 0.3 && near (peakHz (L, 30000, 16384, sr), 440.0, 2.0), "crossfaded loop sustains at pitch");
        // retrigger: two separate notes on the same row each restart the sample
        s->loopMode = LoopMode::None;
        Canvas two (64, 72, false);
        for (int x : { 0, 1, 2, 40, 41, 42 }) two.active().r.at (x, two.rowToY (36)) = two.active().g.at (two.rowToY (36), 0) = 1.0f;
        for (int x : { 0, 1, 2, 40, 41, 42 }) two.active().g.at (x, two.rowToY (36)) = 1.0f;
        render (two, s, L, R);
        CHECK (rms (L, 100, 2900) > 0.3 && rms (L, 40100, 42900) > 0.3 && rms (L, 20000, 39000) < 1e-4, "each note start retriggers the sample");
        // Natural loop uses file loop points
        auto nat = std::make_shared<SampleData> (*sineSample (220.0, 48000.0, 0.5));
        nat->loopStart = 12000; nat->loopEnd = 12000 + 218 * 30;   // ~30 whole cycles
        s->zones[0].sample = nat; s->loopMode = LoopMode::Natural;
        render (toneCanvas (36), s, L, R);
        CHECK (rms (L, 30000, 60000) > 0.3, "natural loop sustains");
    }

    // MultiSampler: low zone = 220 Hz sine (root A2), high zone = 1000 Hz sine (root C4 = 72) from note 60 up
    {
        auto m = std::make_shared<Instrument>();
        m->type = InstrumentType::MultiSampler; m->loopMode = LoopMode::Normal;
        SampleZone lo; lo.sample = sineSample (220.0, 44100.0, 1.0); lo.rootNote = 57;
        SampleZone hi; hi.sample = sineSample (1000.0, 44100.0, 1.0); hi.rootNote = 72;
        m->zones = { lo, hi };
        m->autoRanges();
        CHECK (m->zones[0].highNote == 64 && m->zones[1].lowNote == 65, "auto ranges split between roots (%d / %d)", m->zones[0].highNote, m->zones[1].lowNote);
        CHECK (m->zoneForNote (40) == 0 && m->zoneForNote (100) == 1, "zone lookup");
        render (toneCanvas (24), m, L, R);   // 220 Hz, note 57 -> low zone at root -> 220 Hz
        CHECK (near (peakHz (L, 8000, 16384, sr), 220.0, 2.0), "multisampler low zone");
        render (toneCanvas (39), m, L, R);   // row 39 = C5 523.25 Hz (note 72) -> high zone at its root: 1000 Hz sample
        CHECK (near (peakHz (L, 8000, 16384, sr), 1000.0, 3.0), "multisampler high zone plays its sample at root");
    }

    // Attack / release times
    {
        auto w = std::make_shared<Instrument>();
        w->attackMs = 200.0f; w->releaseMs = 300.0f;
        render (toneCanvas (36, 10, 40), w, L, R);   // note from column 10 to 40 (0.227 s .. 0.907 s)
        const size_t on = (size_t) (10 * 1000), off = (size_t) (40 * 1000);
        double early = rms (L, on, on + 2000), late = rms (L, on + 9000, on + 11000);
        double afterOff = rms (L, off + 6000, off + 8000), gone = rms (L, off + 14000, off + 16000);
        CHECK (early < 0.25 && late > 0.6 && afterOff > 0.1 && gone < 1e-4, "attack/release %g %g %g %g", early, late, afterOff, gone);
    }

    // note names in sample file names
    CHECK (Instrument::noteFromName ("Piano C3.wav") == 60 && Instrument::noteFromName ("bass_F#2.aif") == 54
           && Instrument::noteFromName ("Strings-A-1.L.wav") == 21 && Instrument::noteFromName ("kick.wav") == -1
           && Instrument::noteFromName ("Pad Eb4.wav") == 75, "note names from file names");
}

static void testDisplacementAndAmpMap()
{
    Canvas cv (32, 40, false);
    auto& L = cv.active();
    for (int x = 0; x < 32; ++x) L.r.at (x, 20) = L.g.at (x, 20) = 1.0f;
    Rect all { 0, 0, 32, 40 };
    Plane grey; grey.resize (4, 4); std::fill (grey.d.begin(), grey.d.end(), 0.5f);
    Plane white = grey; std::fill (white.d.begin(), white.d.end(), 1.0f);
    Plane black = grey; std::fill (black.d.begin(), black.d.end(), 0.0f);

    Layer a = L; displace (a, all, grey, 5, 5, true);
    CHECK (a.r.d == L.r.d, "grey map leaves the picture unchanged");
    Layer b = L; displace (b, all, white, 0, 3, false);
    CHECK (b.r.at (10, 17) == 1.0f && b.r.at (10, 20) == 0.0f, "white moves content up (higher pitch)");
    Layer c = L; displace (c, all, black, 0, 3, false);
    CHECK (c.r.at (10, 23) == 1.0f, "black moves content down");
    // a vertical line moved right (later) by white with amountX
    Layer v; v.resize (32, 40); for (int y = 0; y < 40; ++y) v.r.at (8, y) = v.g.at (8, y) = 1.0f;
    displace (v, all, white, 4, 0, false);
    CHECK (v.r.at (12, 10) == 1.0f && v.r.at (8, 10) == 0.0f, "white moves content later in time");
    // anti-aliased half-pixel shift spreads the line over two rows
    Layer h = L; displace (h, all, white, 0, 0.5f, true);
    CHECK (near (h.r.at (10, 20), 0.5, 1e-5) && near (h.r.at (10, 19), 0.5, 1e-5), "anti-aliased displacement is smooth");
    // vibrato map bends a held note up and down
    Layer vib = L; displace (vib, all, makeDisplacementMap (DisplacementMap::Vibrato), 0, 2, false);
    int ups = 0, downs = 0;
    for (int x = 0; x < 32; ++x) { if (vib.r.at (x, 18) > 0.5f) ++ups; if (vib.r.at (x, 22) > 0.5f) ++downs; }
    CHECK (ups > 4 && downs > 4, "vibrato map bends up and down (%d/%d)", ups, downs);
    for (int m = 0; m < (int) DisplacementMap::NumMaps; ++m)
    {
        auto p = makeDisplacementMap ((DisplacementMap) m, 64, 32);
        float lo = 1, hi = 0; for (float x : p.d) { lo = std::min (lo, x); hi = std::max (hi, x); }
        CHECK (lo >= 0 && hi <= 1 && hi - lo > 0.2f, "map %s has range", displacementMapName ((DisplacementMap) m));
    }

    // amplitude map
    std::vector<float> flat (64, 0.5f);
    auto g = amplitudeMapGains (flat, 1.0f, 10);
    CHECK (near (g[0], 1.0, 1e-6) && near (g[9], 1.0, 1e-6), "flat amplitude map = unity");
    std::vector<float> tilt (64); for (size_t i = 0; i < 64; ++i) tilt[i] = 1.0f - (float) i / 63.0f;   // bottom +12 dB, top silent
    g = amplitudeMapGains (tilt, 0.5f, 5);
    CHECK (near (g[0], 2.0, 1e-4) && near (g[4], 0.0, 1e-6) && near (g[2], 0.5, 1e-4), "amplitude map curve and gain (%f %f %f)", g[0], g[2], g[4]);
    // effect on sound: a row with gain 0 is silent
    Tuning t; TimeBase tb; tb.spp = 1000;
    Canvas tone (16, 72, false);
    for (int x = 0; x < 16; ++x) tone.active().r.at (x, tone.rowToY (36)) = tone.active().g.at (x, tone.rowToY (36)) = 1.0f;
    std::vector<float> gains (72, 1.0f); gains[36] = 0.0f;
    auto sc = Score::build (tone, t, tb, std::make_shared<Wavetable>(), &gains);
    std::vector<float> outL, outR;
    renderScore (sc, 44100, PhaseMode::None, 1.0f, 4.0f, outL, outR);
    CHECK (rms (outL, 0, outL.size()) == 0.0, "amplitude map silences a row");
}

static void testImageFilter()
{
    const double sr = 44100;
    const int n = (int) (2.0 * sr);
    std::mt19937 rng (5);
    std::normal_distribution<float> nd (0.0f, 0.2f);
    std::vector<float> noise ((size_t) n);
    for (auto& v : noise) v = nd (rng);
    Tuning t;   // semitones from 55 Hz
    auto picture = [&] (float value, int w = 64, int h = 96)
    {
        Canvas c (w, h, true);
        for (auto& v : c.active().r.d) v = value;
        for (auto& v : c.active().g.d) v = value;
        return c;
    };
    std::vector<float> L, R;
    const int fade = (int) (0.025 * sr);

    // 50 % grey passes the sound unchanged (after the 25 ms fade-in)
    auto grey = picture (0.5f);
    renderImageFilter (FilterPicture::build (grey, t), noise.data(), nullptr, n, sr, L, R);
    double err = 0, ref = 0;
    for (int i = fade; i < n; ++i) { err += (L[(size_t) i] - noise[(size_t) i]) * (L[(size_t) i] - noise[(size_t) i]); ref += noise[(size_t) i] * noise[(size_t) i]; }
    CHECK ((int) L.size() == n && std::sqrt (err / ref) < 1e-3, "grey = unchanged (rel. error %g)", std::sqrt (err / ref));
    CHECK (std::abs (L[10]) <= std::abs (noise[10]) * 0.02f + 1e-6f, "fades in over 25 ms");

    // black removes everything; white = +12 dB
    renderImageFilter (FilterPicture::build (picture (0.0f), t), noise.data(), nullptr, n, sr, L, R);
    CHECK (rms (L, 0, (size_t) n) < 1e-6, "black removes the sound");
    renderImageFilter (FilterPicture::build (picture (1.0f), t), noise.data(), nullptr, n, sr, L, R);
    CHECK (near (rms (L, fade, (size_t) n) / rms (noise, fade, (size_t) n), 4.0, 0.02), "white = +12 dB");

    // one grey row at 880 Hz (row 48), black elsewhere: a band-pass around 880 Hz
    Canvas band = picture (0.0f);
    for (int x = 0; x < 64; ++x) band.active().r.at (x, band.rowToY (48)) = band.active().g.at (x, band.rowToY (48)) = 0.5f;
    renderImageFilter (FilterPicture::build (band, t), noise.data(), nullptr, n, sr, L, R);
    double in880 = bandEnergy (L, 20000, 32768, sr, 880), in2000 = bandEnergy (L, 20000, 32768, sr, 2000), in300 = bandEnergy (L, 20000, 32768, sr, 300);
    CHECK (near (peakHz (L, 20000, 32768, sr), 880.0, 60.0) && in880 > 100 * in2000 && in880 > 100 * in300,
           "single row = band-pass at its pitch (%g %g %g, peak %.0f Hz)", in880, in2000, in300, peakHz (L, 20000, 32768, sr));

    // time: left half black, right half grey -> silent first second, sound in the second
    Canvas half = picture (0.5f);
    for (int y = 0; y < 96; ++y) for (int x = 0; x < 32; ++x) half.active().r.at (x, y) = half.active().g.at (x, y) = 0.0f;
    renderImageFilter (FilterPicture::build (half, t), noise.data(), nullptr, n, sr, L, R);
    CHECK (rms (L, 2000, 18000) < 1e-3 && near (rms (L, 70000, 86000), rms (noise, 70000, 86000), 0.01), "columns follow the sound's time line");

    // stereo: red only -> right channel silent, left passes
    Canvas red = picture (0.5f);
    for (auto& v : red.active().g.d) v = 0.0f;
    renderImageFilter (FilterPicture::build (red, t), noise.data(), nullptr, n, sr, L, R);
    CHECK (rms (R, 0, (size_t) n) < 1e-6 && rms (L, fade, (size_t) n) > 0.15, "red = left gain, green = right gain");

    // streaming from a seek point gives the same samples as the offline render
    renderImageFilter (FilterPicture::build (band, t), noise.data(), nullptr, n, sr, L, R);
    StreamingImageFilter sf;
    sf.setPicture (FilterPicture::build (band, t));
    sf.setSource (noise.data(), nullptr, n, sr);
    const int s0 = StreamingImageFilter::hop * 20;
    sf.seek (s0);
    std::vector<float> a (5000), b (5000);
    sf.process (a.data(), b.data(), 1000);
    sf.process (a.data() + 1000, b.data() + 1000, 4000);
    double d = 0; for (int i = 0; i < 5000; ++i) d = std::max (d, (double) std::abs (a[(size_t) i] - L[(size_t) (s0 + i)]));
    CHECK (d < 1e-5, "streaming preview matches offline render (max diff %g)", d);
    sf.seek (n - 100); sf.process (a.data(), b.data(), 300);
    CHECK (sf.finished() && a[250] == 0.0f, "streaming stops at the end of the sound");
}

int main()
{
    testImageFilter();
    testDisplacementAndAmpMap();
    testInstruments();
    testVoiceFeatures();
    testTuning();
    testSynthesis();
    testAnalysis();
    testProcesses();
    testPainter();
    std::printf ("%d checks, %d failures\n", checks, failures);
    return failures ? 1 : 0;
}
