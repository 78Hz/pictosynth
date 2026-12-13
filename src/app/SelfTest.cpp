// `Pictosynth --selftest <dir>`: exercises the document layer and the real-time
#if defined(__GNUC__)
 #pragma GCC diagnostic ignored "-Wfloat-equal"
#endif
// audio hand-off without a GUI or sound card. Prints PASS/FAIL lines.
#include <JuceHeader.h>
#include "Document.h"
#include "PluginProcessor.h"
#include "PresetLibrary.h"
#include "FFT.h"
#include <thread>

static int fails = 0;
static juce::String logText;   // also written to <dir>/selftest.txt (Windows GUI apps have no console)
static void expect (bool ok, const char* what)
{
    std::printf ("%s  %s\n", ok ? "PASS" : "FAIL", what);
    logText << (ok ? "PASS  " : "FAIL  ") << what << "\n";
    if (! ok) ++fails;
}

int runSelfTest (const juce::File& dir)
{
    dir.createDirectory();
    juce::String err;
    Document doc;
    doc.canvas = ps::Canvas (256, 72, true);
    auto& L = doc.canvas.layers[0];
    for (int x = 20; x < 200; ++x) { L.r.at (x, doc.canvas.rowToY (36)) = 0.8f; L.g.at (x, doc.canvas.rowToY (24)) = 0.6f; }
    doc.canvas.addLayer ("Second");
    doc.canvas.layers[1].r.at (5, 5) = 0.5f;
    doc.canvas.grid.at (3, 3) = 0.25f;
    doc.tuning.setType (ps::TuningType::Quartertones);
    doc.timeBase.setBpm (90);
    doc.comments = "self test";

    // project round trip
    auto proj = dir.getChildFile ("t.pxs");
    expect (doc.saveProject (proj, err), "save project");
    Document d2;
    expect (d2.loadProject (proj, err), "load project");
    bool same = d2.canvas.width() == 256 && d2.canvas.height() == 72 && d2.canvas.layers.size() == 2
             && d2.canvas.layers[0].r.d == doc.canvas.layers[0].r.d && d2.canvas.layers[0].g.d == doc.canvas.layers[0].g.d
             && d2.canvas.layers[1].name == "Second" && d2.canvas.grid.at (3, 3) == 0.25f
             && d2.tuning.getType() == ps::TuningType::Quartertones && std::abs (d2.timeBase.bpm() - 90) < 1e-6
             && d2.comments == "self test";
    expect (same, "project contents identical after reload");

    // custom tuning survives a round trip
    ps::Scale s; std::string e2;
    ps::Tuning::parseScl ("x\n3\n 5/4\n 3/2\n 2/1\n", s, e2);
    doc.tuning.setCustomScale (s);
    doc.saveProject (proj, err);
    Document d3; d3.loadProject (proj, err);
    expect (d3.tuning.getType() == ps::TuningType::Custom && std::abs (d3.tuning.frequencyForRow (1) - d3.tuning.baseFrequency() * 1.25) < 1e-6,
            "custom .scl tuning stored in project");
    doc.tuning.setType (ps::TuningType::Semitones);

    // PNG export / import
    auto png = dir.getChildFile ("t.png");
    expect (doc.exportImage (png, err), "export PNG");
    Document d4; d4.canvas = ps::Canvas (256, 72, true);
    expect (d4.importImage (png, err), "import PNG");
    expect (std::abs (d4.canvas.layers[0].r.at (100, d4.canvas.rowToY (36)) - 0.8f) < 0.01f
            && std::abs (d4.canvas.layers[0].g.at (100, d4.canvas.rowToY (24)) - 0.6f) < 0.01f, "PNG pixels preserved (8-bit)");

    // render -> analyze round trip through real files
    auto wav = dir.getChildFile ("t.wav");
    doc.canvas.layers.resize (1);
    doc.canvas.activeLayer = 0;
    expect (doc.renderToFile (wav, true, 1, err), "render WAV");
    auto aif = dir.getChildFile ("t.aif");
    expect (doc.renderToFile (aif, true, 2, err), "render AIFF x2 loops");
    std::unique_ptr<juce::AudioFormatReader> rd (doc.formats.createReaderFor (wav));
    expect (rd && rd->numChannels == 2 && std::abs ((double) rd->lengthInSamples / 44100.0 - doc.timeBase.secondsForWidth (256)) < 0.05,
            "WAV has expected channels and duration");
    std::unique_ptr<juce::AudioFormatReader> ra (doc.formats.createReaderFor (aif));
    expect (ra && std::abs ((double) ra->lengthInSamples / (double) rd->lengthInSamples - 2.0) < 0.02, "AIFF loop length doubled");

    Document d5; d5.canvas = ps::Canvas (256, 72, true);
    expect (d5.analyzeSoundFile (wav, false, err), "analyze WAV");
    const auto& A = d5.canvas.layers[0];
    float l440 = A.r.at (100, d5.canvas.rowToY (36)), r440 = A.g.at (100, d5.canvas.rowToY (36));
    float r220 = A.g.at (100, d5.canvas.rowToY (24)), l220 = A.r.at (100, d5.canvas.rowToY (24));
    std::printf ("      analysis: 440 L %.2f R %.2f | 220 L %.2f R %.2f\n", l440, r440, l220, r220);
    expect (l440 > 0.3f && r440 < 0.05f && r220 > 0.2f && l220 < 0.05f, "analysis recovers pitch, time and pan");
    expect (d5.analyzeSoundFile (wav, true, err) && d5.canvas.grid.at (100, d5.canvas.rowToY (36)) > 0.3f, "analyze into grid layer");

    // instruments: a rendered WAV becomes a Sampler sample, pitched by the rows
    {
        Document ds;
        ds.canvas = ps::Canvas (64, 72, false);
        for (int x = 0; x < 64; ++x) ds.canvas.layers[0].r.at (x, ds.canvas.rowToY (24)) = ds.canvas.layers[0].g.at (x, ds.canvas.rowToY (24)) = 1.0f;  // 220 Hz
        auto toneWav = dir.getChildFile ("tone A2.wav");
        ds.renderToFile (toneWav, true, 1, err);
        Document dp;
        dp.canvas = ps::Canvas (64, 72, false);
        for (int x = 0; x < 64; ++x) dp.canvas.layers[0].r.at (x, dp.canvas.rowToY (36)) = dp.canvas.layers[0].g.at (x, dp.canvas.rowToY (36)) = 1.0f; // 440 Hz
        dp.instrument.type = ps::InstrumentType::Sampler;
        dp.instrument.loopMode = ps::LoopMode::Crossfaded;
        expect (dp.loadSample (toneWav, 0, err) && dp.instrument.zones.size() == 1, "load a WAV into the Sampler");
        expect (dp.instrument.zones[0].rootNote == 57, "base pitch read from the file name (A2)");
        std::vector<float> outL, outR;
        ps::renderScore (dp.buildScore(), 44100.0, ps::PhaseMode::None, 1.0f, 4.0f, outL, outR);
        std::vector<float> mid (outL.begin() + 20000, outL.begin() + 52768);
        size_t n = 32768; std::vector<std::complex<double>> sp (n);
        for (size_t i = 0; i < n; ++i) sp[i] = mid[i] * (0.5 - 0.5 * std::cos (2 * M_PI * i / (n - 1)));
        ps::fft (sp);
        size_t best = 1; for (size_t k = 1; k < n / 2; ++k) if (std::abs (sp[k]) > std::abs (sp[best])) best = k;
        double hz = best * 44100.0 / n;
        std::printf ("      sampler row at 440 Hz plays %.1f Hz\n", hz);
        expect (std::abs (hz - 440.0) < 3.0, "sampler plays the sample at the row's pitch");

        // MultiSampler from several files with note names
        auto f2 = dir.getChildFile ("tone C4.wav");
        toneWav.copyFileTo (f2);
        Document dm;
        dm.instrument.type = ps::InstrumentType::MultiSampler;
        juce::Array<juce::File> files { toneWav, f2 };
        expect (dm.addSamples (files, err) == 2 && dm.instrument.zones[0].rootNote == 57 && dm.instrument.zones[1].rootNote == 72
                && dm.instrument.zones[0].highNote < dm.instrument.zones[1].lowNote, "MultiSampler built from note names with auto ranges");

        // projects keep instruments and samples
        dp.instrument.gain = 0.7f; dp.instrument.attackMs = 12.0f;
        dp.instrument.osc[1].ratio = 1.5f; dp.instrument.mwMode = ps::MultiWaveMode::FMChain;
        auto pf = dir.getChildFile ("sampler.pxs");
        dp.saveProject (pf, err);
        Document dr;
        dr.loadProject (pf, err);
        auto& a = dp.instrument; auto& b = dr.instrument;
        expect (b.type == a.type && b.loopMode == a.loopMode && b.zones.size() == 1 && b.zones[0].sample
                && b.zones[0].sample->left == a.zones[0].sample->left && b.zones[0].rootNote == 57
                && std::abs (b.gain - 0.7f) < 1e-6f && std::abs (b.attackMs - 12.0f) < 1e-6f
                && std::abs (b.osc[1].ratio - 1.5f) < 1e-6f && b.mwMode == ps::MultiWaveMode::FMChain,
                "project round trip keeps the instrument and its samples");
    }

    // amplitude map and displacement survive projects; displacement is undoable
    {
        Document da;
        da.canvas = ps::Canvas (32, 72, false);
        for (int x = 0; x < 32; ++x) da.canvas.layers[0].r.at (x, 30) = da.canvas.layers[0].g.at (x, 30) = 1.0f;
        for (size_t i = 0; i < 64; ++i) da.ampMapCurve[i] = (float) i / 63.0f;
        da.ampMapGain = 0.8f;
        da.applyDisplacement (ps::makeDisplacementMap (ps::DisplacementMap::Vibrato), 0, 3, true);
        bool bent = da.canvas.layers[0].r.at (30 % 32, 30) < 1.0f || da.canvas.layers[0].r.at (4, 27) > 0.0f;
        da.undo();
        expect (bent && da.canvas.layers[0].r.at (4, 30) == 1.0f, "displacement map bends the picture and undoes");
        auto pf = dir.getChildFile ("ampmap.pxs");
        da.saveProject (pf, err);
        Document db; db.loadProject (pf, err);
        expect (db.ampMapCurve == da.ampMapCurve && std::abs (db.ampMapGain - 0.8f) < 1e-6f && db.ampMapEnabled, "amplitude map saved in the project");
        auto sc = db.buildScore();
        expect (sc->rowGain[0] < 0.01f && sc->rowGain[71] > 3.0f, "amplitude map reaches the synth (row gains)");
    }

    // presets: factory library installs, every preset loads and makes sound; add / step / delete
    {
        PresetLibrary lib (dir.getChildFile ("Presets"));
        lib.getRoot().deleteRecursively();
        int n = lib.installFactoryPresets (false);
        lib.setLibrary (PresetLibrary::factoryName);
        auto list = lib.getPresets();
        expect (n == PresetLibrary::numFactoryPresets() && list.size() == n, "factory presets installed");
        bool allSound = true;
        for (auto& f : list)
        {
            Document d;
            if (! d.loadProject (f, err)) { allSound = false; std::printf ("      cannot load %s\n", f.getFileName().toRawUTF8()); continue; }
            std::vector<float> pl, pr;
            ps::renderScore (d.buildScore(), 44100.0, d.phaseMode, d.level, d.rampMs, pl, pr);
            double e = 0; bool finite = true; float peak = 0;
            for (size_t i = 0; i < pl.size(); ++i) { e += pl[i] * pl[i] + pr[i] * pr[i]; finite &= std::isfinite (pl[i]) && std::isfinite (pr[i]); peak = std::max (peak, std::max (std::abs (pl[i]), std::abs (pr[i]))); }
            double rmsv = std::sqrt (e / std::max<size_t> (1, 2 * pl.size()));
            std::printf ("      %-24s %5.1f s  rms %.3f  peak %.2f  %s\n", f.getFileNameWithoutExtension().toRawUTF8(),
                         pl.size() / 44100.0, rmsv, peak, ps::instrumentTypeName (d.instrument.type));
            logText << "      " << f.getFileNameWithoutExtension() << ": rms " << juce::String (rmsv, 3) << ", peak " << juce::String (peak, 2) << "\n";
            if (! finite || rmsv < 0.02 || peak < 0.4f || peak > 0.8f) allSound = false;
        }
        expect (allSound, "every factory preset loads and plays at an even level (peak 0.4-0.8)");
        expect (lib.installFactoryPresets (false) == 0, "reinstall without overwrite keeps user edits");

        lib.setLibrary ("Mine");
        Document d; d.loadDemo();
        auto a = lib.addPreset (d, "Pad", err), b = lib.addPreset (d, "Pad", err);
        expect (a.existsAsFile() && b.existsAsFile() && a != b && lib.getPresets().size() == 2, "add preset (unique names)");
        expect (lib.neighbour (a, 1) == b && lib.neighbour (b, 1) == a && lib.neighbour (a, -1) == b, "next / previous wrap around");
        expect (lib.deletePreset (b) && lib.getPresets().size() == 1 && lib.getLibraries().contains ("Mine"), "delete preset");
        Document r; r.loadProject (a, err);
        expect (r.canvas.layers[0].r.d == d.canvas.layers[0].r.d && r.instrument.type == d.instrument.type, "a preset reloads identically");
    }

    // Image Filter room: load a sound, preview through processBlock, render, apply, batch, plugin state
    {
        PictosynthProcessor p;
        auto snd = dir.getChildFile ("filter-src.wav");
        {
            // two seconds of a 220 Hz + 3520 Hz mix
            Document dd; dd.canvas = ps::Canvas (64, 96, true);
            for (int x = 0; x < 64; ++x) for (int row : { 24, 72 })
                dd.canvas.layers[0].r.at (x, dd.canvas.rowToY (row)) = dd.canvas.layers[0].g.at (x, dd.canvas.rowToY (row)) = 1.0f;
            dd.timeBase.setDuration (2.0, 64);
            dd.renderToFile (snd, true, 1, err);
        }
        expect (p.loadFilterSource (snd, err) && p.getFilterSource()->length() > 80000, "load a sound into the Image Filter");
        // filter picture: keep only the low band (rows below 48 grey, above black)
        auto& fc = p.filterDoc.canvas;
        for (int y = 0; y < fc.height(); ++y)
            for (int x = 0; x < fc.width(); ++x)
            {
                float v = fc.yToRow (y) < 48 ? 0.5f : 0.0f;
                fc.layers[0].r.at (x, y) = fc.layers[0].g.at (x, y) = v;
            }
        p.updateFilterPicture();
        p.prepareToPlay (44100.0, 512);
        juce::AudioBuffer<float> buf (2, 512); juce::MidiBuffer midi;
        p.playFilter (0);
        std::vector<float> rec;
        for (int i = 0; i < 120; ++i) { p.processBlock (buf, midi); rec.insert (rec.end(), buf.getReadPointer (0), buf.getReadPointer (0) + 512); }
        auto energyAt = [&] (const std::vector<float>& x, double hz)
        {
            size_t n = 32768; std::vector<std::complex<double>> sp (n);
            for (size_t i = 0; i < n; ++i) sp[i] = x[i + 10000] * (0.5 - 0.5 * std::cos (2 * M_PI * i / (n - 1)));
            ps::fft (sp);
            size_t k = (size_t) std::lround (hz * n / 44100.0); double m = 0;
            for (size_t j = k - 3; j <= k + 3; ++j) m = std::max (m, std::abs (sp[j]));
            return m;
        };
        double lo = energyAt (rec, 220), hi = energyAt (rec, 3520);
        std::printf ("      filter preview: 220 Hz %.1f, 3520 Hz %.3f\n", lo, hi);
        expect (p.isFilterPlaying() && lo > 1000 * hi, "real-time preview filters the sound (low band kept, high band removed)");
        // a 48 kHz device: preview is resampled and keeps the pitch
        p.prepareToPlay (48000.0, 512);
        p.playFilter (0);
        rec.clear();
        for (int i = 0; i < 120; ++i) { p.processBlock (buf, midi); rec.insert (rec.end(), buf.getReadPointer (0), buf.getReadPointer (0) + 512); }
        {
            size_t n = 32768; std::vector<std::complex<double>> sp (n);
            for (size_t i = 0; i < n; ++i) sp[i] = rec[i + 10000] * (0.5 - 0.5 * std::cos (2 * M_PI * i / (n - 1)));
            ps::fft (sp);
            size_t best = 1; for (size_t k = 1; k < n / 2; ++k) if (std::abs (sp[k]) > std::abs (sp[best])) best = k;
            expect (std::abs (best * 48000.0 / n - 220.0) < 3.0, "preview at another device rate keeps the pitch");
        }
        p.stopFilter();
        for (int i = 0; i < 2; ++i) p.processBlock (buf, midi);
        expect (! p.isFilterPlaying(), "preview stops");

        auto out = dir.getChildFile ("filtered.wav");
        expect (p.renderFilterToFile (out, err) && out.getSize() > 100000, "render the filtered sound to a file");
        expect (p.applyFilterToSource (err) && p.getFilterSource()->length() > 80000, "apply the filter to the sound (iterate)");
        auto folder = dir.getChildFile ("batch"); folder.createDirectory();
        snd.copyFileTo (folder.getChildFile ("a.wav")); snd.copyFileTo (folder.getChildFile ("b.wav"));
        expect (p.processFolder (folder, err) == 2 && folder.getChildFile ("Pictosynth filtered").getChildFile ("a filtered.wav").existsAsFile(),
                "process a folder of sounds");

        // plugin state keeps the filter picture and the sound's location
        juce::MemoryBlock st; p.loadFilterSource (snd, err); p.editorRoom = 1; p.getStateInformation (st);
        PictosynthProcessor q; q.setStateInformation (st.getData(), (int) st.getSize());
        expect (q.filterDoc.canvas.layers[0].r.d == p.filterDoc.canvas.layers[0].r.d && q.getFilterSource()
                && q.getFilterSource()->file == snd && q.editorRoom == 1, "plugin state keeps the Image Filter room");
        // a fresh filter is pass-through
        PictosynthProcessor fresh;
        float mn = 1, mx = 0; for (float v : fresh.filterDoc.canvas.layers[0].r.d) { mn = std::min (mn, v); mx = std::max (mx, v); }
        expect (mn == 0.5f && mx == 0.5f, "a new filter is 50% grey (pass-through)");
    }

    // undo / redo
    float before = doc.canvas.layers[0].r.at (100, doc.canvas.rowToY (36));
    doc.applyProcess (ps::Process::OctaveUp);
    float moved = doc.canvas.layers[0].r.at (100, doc.canvas.rowToY (48));
    doc.undo();
    float back = doc.canvas.layers[0].r.at (100, doc.canvas.rowToY (36));
    doc.redo();
    expect (moved == before && back == before && doc.canvas.layers[0].r.at (100, doc.canvas.rowToY (48)) == before, "process + undo + redo");

    // clipboard
    doc.selection = { 100, 0, 110, 72 };
    doc.copySelection();
    doc.selection = { 0, 0, 10, 72 };
    doc.paste (ps::TransferMode::Maximum);
    expect (doc.canvas.layers[0].r.at (5, doc.canvas.rowToY (48)) == before, "copy / paste");

    // ------------------------------------------- audio device back-ends ----
    {
        juce::AudioDeviceManager dm;
        juce::OwnedArray<juce::AudioIODeviceType> types;
        dm.createAudioDeviceTypes (types);
        juce::StringArray names;
        for (auto* t : types) names.add (t->getTypeName());
        std::printf ("      audio device types: %s\n", names.joinIntoString (", ").toRawUTF8());
        logText << "      audio device types: " << names.joinIntoString (", ") << "\n";
       #if JUCE_WINDOWS
        expect (names.contains ("ASIO") == (JUCE_ASIO != 0) && names.contains ("Windows Audio"), "Windows standalone offers ASIO and WASAPI");
       #elif JUCE_MAC
        expect (names.contains ("CoreAudio"), "macOS standalone offers CoreAudio");
       #elif JUCE_LINUX
        expect (names.contains ("ALSA") && names.contains ("JACK") == (JUCE_JACK != 0), "Linux standalone offers ALSA and JACK");
       #endif
    }

    // ------------------------------------------------ plugin processor ----
    auto setParam = [] (PictosynthProcessor& p, const char* id, float v)
    {
        auto* prm = p.params.getParameter (id);
        prm->setValueNotifyingHost (prm->convertTo0to1 (v));
    };
    auto peakHz = [] (const std::vector<float>& x, double sr)
    {
        size_t n = 1; while (n < x.size()) n <<= 1;
        std::vector<std::complex<double>> b (n);
        for (size_t i = 0; i < x.size(); ++i) b[i] = x[i] * (0.5 - 0.5 * std::cos (2 * M_PI * i / (x.size() - 1)));
        ps::fft (b);
        size_t best = 1; for (size_t k = 1; k < n / 2; ++k) if (std::abs (b[k]) > std::abs (b[best])) best = k;
        return best * sr / n;
    };
    auto makeTone = [] (PictosynthProcessor& p)   // one sustained 440 Hz row (semitones, A2 = 220 -> row 36)
    {
        p.doc.canvas = ps::Canvas (128, 72, true);
        for (int x = 0; x < 128; ++x) { auto& lay = p.doc.canvas.layers[0]; lay.r.at (x, p.doc.canvas.rowToY (36)) = 1.0f; lay.g.at (x, p.doc.canvas.rowToY (36)) = 1.0f; }
        p.doc.timeBase.pixelsPerBeat = 32; p.doc.timeBase.setBpm (120);
        p.updateScore();
    };
    const double sr = 48000.0;
    const int bs = 512;

    // 1. threaded: audio thread runs processBlock while the GUI thread edits the picture
    {
        PictosynthProcessor p;
        setParam (p, "mode", 0);
        makeTone (p);
        p.prepareToPlay (sr, bs);
        std::atomic<bool> run { true };
        std::atomic<double> energy { 0 };
        std::atomic<int> blocks { 0 };
        std::thread audioThread ([&]
        {
            juce::AudioBuffer<float> buf (2, bs); juce::MidiBuffer midi;
            while (run)
            {
                p.processBlock (buf, midi);
                energy = energy + buf.getRMSLevel (0, 0, bs);
                ++blocks;
                std::this_thread::sleep_for (std::chrono::microseconds (200));
            }
        });
        p.play (0);
        for (int i = 0; i < 300; ++i)
        {
            p.doc.canvas.layers[0].r.at (i % 128, i % 72) = 1.0f;
            p.updateScore();
            if (i % 50 == 0) { p.doc.phaseMode = (ps::PhaseMode) (i % 5); p.updateSynthSettings(); }
            std::this_thread::sleep_for (std::chrono::milliseconds (2));
        }
        p.stop();
        std::this_thread::sleep_for (std::chrono::milliseconds (30));
        run = false;
        audioThread.join();
        std::printf ("      %d blocks, energy %.2f\n", blocks.load(), energy.load());
        expect (blocks > 100 && energy > 1.0 && ! p.isPlaying(), "processor plays during live edits (threaded), then stops");
    }

    // 2. MIDI notes: root C3 (60); note 72 plays the picture an octave up; note-off releases
    {
        PictosynthProcessor p;
        setParam (p, "mode", 2); setParam (p, "root", 60); setParam (p, "release", 20); setParam (p, "loop", 1);
        makeTone (p);
        p.prepareToPlay (sr, bs);
        juce::AudioBuffer<float> buf (2, bs);
        std::vector<float> rec;
        juce::MidiBuffer midi;
        midi.addEvent (juce::MidiMessage::noteOn (1, 72, (juce::uint8) 100), 100);
        p.processBlock (buf, midi);
        float firstBlockHead = buf.getRMSLevel (0, 0, 100);
        midi.clear();
        for (int i = 0; i < 40; ++i) { p.processBlock (buf, midi); rec.insert (rec.end(), buf.getReadPointer (0), buf.getReadPointer (0) + bs); }
        double f = peakHz (rec, sr);
        std::printf ("      MIDI note 72 -> %.1f Hz\n", f);
        expect (firstBlockHead == 0.0f && std::abs (f - 880.0) < 3.0, "MIDI note starts at its sample offset and transposes (+12 st -> 880 Hz)");
        midi.addEvent (juce::MidiMessage::noteOff (1, 72), 0);
        p.processBlock (buf, midi); midi.clear();
        for (int i = 0; i < 4; ++i) p.processBlock (buf, midi);
        expect (buf.getRMSLevel (0, 0, bs) == 0.0f && ! p.isPlaying(), "note-off releases the voice");

        // polyphony: two notes at once
        midi.addEvent (juce::MidiMessage::noteOn (1, 60, (juce::uint8) 127), 0);
        midi.addEvent (juce::MidiMessage::noteOn (1, 67, (juce::uint8) 127), 0);
        p.processBlock (buf, midi); midi.clear();
        rec.clear();
        for (int i = 0; i < 40; ++i) { p.processBlock (buf, midi); rec.insert (rec.end(), buf.getReadPointer (0), buf.getReadPointer (0) + bs); }
        size_t n = 1; while (n < rec.size()) n <<= 1;
        std::vector<std::complex<double>> sp (n);
        for (size_t i = 0; i < rec.size(); ++i) sp[i] = rec[i];
        ps::fft (sp);
        auto mag = [&] (double hz) { size_t k = (size_t) std::lround (hz * n / sr); double m = 0; for (size_t j = k - 2; j <= k + 2; ++j) m = std::max (m, std::abs (sp[j])); return m; };
        double m440 = mag (440), m659 = mag (659.26), m550 = mag (550);
        expect (m440 > 10 * m550 && m659 > 10 * m550, "two MIDI notes sound together (440 + 659 Hz)");
    }

    // 3. host sync: the picture follows the host's beat position and tempo
    {
        struct FakeHead : juce::AudioPlayHead
        {
            double ppq = 0, bpm = 120; bool playing = true;
            juce::Optional<PositionInfo> getPosition() const override
            {
                PositionInfo i; i.setIsPlaying (playing); i.setPpqPosition (ppq); i.setBpm (bpm); return i;
            }
        } head;
        PictosynthProcessor p;
        setParam (p, "mode", 1); setParam (p, "loop", 1);
        makeTone (p);
        p.doc.timeBase.setBpm (60);   // picture's own tempo differs from the host's
        p.updateScore();
        p.setPlayHead (&head);
        p.prepareToPlay (sr, bs);
        juce::AudioBuffer<float> buf (2, bs); juce::MidiBuffer midi;
        // host plays from beat 1.5 at 120 BPM: column = 1.5 * 32 = 48
        head.ppq = 1.5;
        p.processBlock (buf, midi);
        double c0 = p.positionColumns();
        // advance one second of audio = 2 beats at 120 BPM = 64 columns
        for (int i = 0; i < (int) (sr / bs); ++i)
        {
            head.ppq += bs / sr * head.bpm / 60.0;
            p.processBlock (buf, midi);
        }
        double c1 = p.positionColumns();
        double advanced = std::fmod (c1 - c0 + 128.0, 128.0);
        std::printf ("      host sync: start col %.1f, advanced %.1f cols in 1 s at 120 BPM\n", c0, advanced);
        expect (std::abs (c0 - 48.0 - bs / sr * 2 * 32) < 1.0 && std::abs (advanced - 64.0) < 2.0, "host sync follows host position and tempo");
        // host jumps (relocate) to beat 3 -> column 96
        head.ppq = 3.0;
        p.processBlock (buf, midi);
        expect (std::abs (p.positionColumns() - 96.0 - bs / sr * 64) < 1.0, "host relocation is followed");
        head.playing = false;
        for (int i = 0; i < 6; ++i) p.processBlock (buf, midi);
        expect (buf.getRMSLevel (0, 0, bs) == 0.0f, "host stop silences");
    }

    // 4. plugin state round trip (picture + parameters)
    {
        PictosynthProcessor a;
        a.doc.loadDemo();
        setParam (a, "transpose", 7); setParam (a, "voices", 6); setParam (a, "mode", 1);
        a.editorWidth = 1111;
        juce::MemoryBlock state;
        a.getStateInformation (state);
        PictosynthProcessor b;
        b.setStateInformation (state.getData(), (int) state.getSize());
        bool sameState = b.doc.canvas.layers[0].r.d == a.doc.canvas.layers[0].r.d
                 && (int) b.params.getRawParameterValue ("transpose")->load() == 7
                 && (int) b.params.getRawParameterValue ("voices")->load() == 6
                 && b.getMode() == PictosynthProcessor::Mode::HostSync && b.editorWidth == 1111;
        std::printf ("      state size %zu bytes\n", state.getSize());
        expect (sameState, "plugin state round trip (picture, parameters, editor size)");
        b.setStateInformation ("garbage!", 8);
        expect (b.doc.canvas.width() == 512, "corrupt state is ignored safely");
    }

    std::printf ("%s (%d failures)\n", fails ? "SELFTEST FAILED" : "SELFTEST OK", fails);
    logText << (fails ? "SELFTEST FAILED" : "SELFTEST OK") << " (" << fails << " failures)\n";
    dir.getChildFile ("selftest.txt").replaceWithText (logText);
    return fails ? 1 : 0;
}
