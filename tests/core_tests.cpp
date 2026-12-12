// Headless tests for the Pictosynth core. Build: see CMakeLists (target core_tests).
#include "../src/core/Tuning.h"
#include "../src/core/Canvas.h"
#include "../src/core/ImageSynth.h"
#include "../src/core/Analyzer.h"
#include "../src/core/Processes.h"
#include "../src/core/Painter.h"
#include "../src/core/FFT.h"
#include <cstdio>
#include <cmath>
#include <vector>
#include <string>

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

int main()
{
    testVoiceFeatures();
    testTuning();
    testSynthesis();
    testAnalysis();
    testProcesses();
    testPainter();
    std::printf ("%d checks, %d failures\n", checks, failures);
    return failures ? 1 : 0;
}
