#include "PresetLibrary.h"
#include <random>

PresetLibrary::PresetLibrary (juce::File r) : root (std::move (r)) {}

juce::File PresetLibrary::defaultRoot()
{
   #if JUCE_LINUX || JUCE_BSD
    auto base = juce::File::getSpecialLocation (juce::File::userHomeDirectory).getChildFile (".config");
   #else
    auto base = juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory);
   #endif
   #if JUCE_MAC
    base = base.getChildFile ("Application Support");
   #endif
    return base.getChildFile ("Pictosynth").getChildFile ("Presets");
}

juce::StringArray PresetLibrary::getLibraries() const
{
    juce::StringArray names;
    for (auto& d : root.findChildFiles (juce::File::findDirectories, false))
        names.add (d.getFileName());
    names.sort (true);
    return names;
}

void PresetLibrary::setLibrary (const juce::String& name)
{
    library = juce::File::createLegalFileName (name.trim()).isEmpty() ? juce::String (factoryName) : juce::File::createLegalFileName (name.trim());
    libraryFolder().createDirectory();
}

juce::Array<juce::File> PresetLibrary::getPresets() const
{
    auto files = libraryFolder().findChildFiles (juce::File::findFiles, false, "*.pxs");
    std::sort (files.begin(), files.end(), [] (const juce::File& a, const juce::File& b)
               { return a.getFileName().compareNatural (b.getFileName()) < 0; });
    return files;
}

int PresetLibrary::indexOf (const juce::File& f) const { return getPresets().indexOf (f); }

juce::File PresetLibrary::neighbour (const juce::File& current, int delta) const
{
    auto list = getPresets();
    if (list.isEmpty()) return {};
    int i = list.indexOf (current);
    if (i < 0) return delta >= 0 ? list.getFirst() : list.getLast();
    i = ((i + delta) % list.size() + list.size()) % list.size();
    return list[i];
}

juce::File PresetLibrary::addPreset (Document& doc, const juce::String& name, juce::String& error)
{
    libraryFolder().createDirectory();
    auto clean = juce::File::createLegalFileName (name.trim());
    if (clean.isEmpty()) clean = "Preset";
    auto f = libraryFolder().getNonexistentChildFile (clean, ".pxs", false);
    if (! doc.saveProject (f, error)) return {};
    return f;
}

bool PresetLibrary::savePreset (Document& doc, const juce::File& f, juce::String& error)
{
    return doc.saveProject (f, error);
}

bool PresetLibrary::deletePreset (const juce::File& f)
{
    return f.existsAsFile() && f.isAChildOf (root) && f.deleteFile();
}

// ------------------------------------------------------- factory presets ----
namespace
{
    struct PresetPainter
    {
        Document& d;
        void reset (int w, int h, bool stereo)
        {
            d.canvas = ps::Canvas (w, h, stereo);
            d.tuning = ps::Tuning();
            d.timeBase = ps::TimeBase();
            d.instrument = ps::Instrument();
            d.ampMapCurve.assign (64, 0.5f); d.ampMapGain = 1.0f; d.ampMapEnabled = true;
            d.phaseMode = ps::PhaseMode::LargeStereo;
            d.level = 0.25f; d.rampMs = 4.0f;
            d.selection = {};
        }
        // amplitude a, pan -1 (left) .. 1 (right)
        void px (int x, int row, float a, float pan)
        {
            auto& c = d.canvas;
            if (x < 0 || x >= c.width() || row < 0 || row >= c.height() || a <= 0) return;
            float l = a * std::min (1.0f, 1.0f - pan), r = a * std::min (1.0f, 1.0f + pan);
            if (! c.isStereo()) l = r = a;
            int y = c.rowToY (row);
            auto& L = c.layers[0];
            L.r.at (x, y) = std::min (1.0f, std::max (L.r.at (x, y), l));
            L.g.at (x, y) = std::min (1.0f, std::max (L.g.at (x, y), r));
        }
        // a note: attack (px), decay time constant (px, 0 = sustained), fade out at the end
        void note (int x0, int len, int row, float a, float pan, float attackPx = 1, float tau = 0)
        {
            for (int i = 0; i < len; ++i)
            {
                float env = std::min (1.0f, (i + 1) / std::max (1.0f, attackPx));
                if (tau > 0) env *= std::exp (-i / tau);
                if (len - i < 4) env *= (len - i) / 4.0f;
                px (x0 + i, row, a * env, pan);
            }
        }
        int row (double hz) const { return d.tuning.rowForFrequency (hz); }
        static double midiHz (int m) { return 440.0 * std::pow (2.0, (m - 69) / 12.0); }
    };

    std::shared_ptr<const ps::Wavetable> wave (ps::Wavetable::Preset p) { return std::make_shared<ps::Wavetable> (ps::Wavetable::preset (p)); }
}

int PresetLibrary::numFactoryPresets() { return 10; }


static juce::String buildFactoryPresetRaw (int index, Document& doc);

juce::String PresetLibrary::buildFactoryPreset (int index, Document& doc)
{
    auto name = buildFactoryPresetRaw (index, doc);
    // Even out loudness: scale the instrument so every factory preset peaks at about -4.5 dBFS
    std::vector<float> L, R;
    ps::renderScore (doc.buildScore(), 22050.0, doc.phaseMode, doc.level, doc.rampMs, L, R);
    float peak = 0;
    for (size_t i = 0; i < L.size(); ++i) peak = std::max (peak, std::max (std::abs (L[i]), std::abs (R[i])));
    if (peak > 1e-4f) doc.instrument.gain = juce::jlimit (0.1f, 16.0f, doc.instrument.gain * 0.6f / peak);
    return name;
}

static juce::String buildFactoryPresetRaw (int index, Document& doc)
{
    PresetPainter P { doc };
    std::mt19937 rng (1000u + (unsigned) index);
    std::uniform_real_distribution<float> uni (0.0f, 1.0f);

    switch (index)
    {
        case 0:
            doc.loadDemo();
            doc.clearHistory();
            return "01 Demo - Am F C G";

        case 1:   // Grain choir: sustained chords, formant sweeps on each chord
        {
            P.reset (512, 96, true);
            doc.timeBase.setBpm (70);
            auto& in = doc.instrument;
            in.type = ps::InstrumentType::GrainSynth; in.grainShape = ps::GrainShape::Hanning;
            in.formant = 3.0f; in.bandwidth = 0.45f; in.sweepOctaves = 1.2f; in.sweepMs = 700.0f;
            in.attackMs = 180.0f; in.releaseMs = 700.0f; in.table = wave (ps::Wavetable::Preset::Sine); in.wavePreset = 0;
            const int chords[4][4] = { { 50, 57, 60, 65 }, { 46, 53, 57, 62 }, { 43, 50, 53, 58 }, { 45, 52, 55, 61 } };
            for (int b = 0; b < 4; ++b)
                for (int k = 0; k < 4; ++k)
                    P.note (b * 128 + 2, 122, P.row (PresetPainter::midiHz (chords[b][k])), 0.55f - k * 0.07f, (k - 1.5f) / 2.0f, 6);
            return "02 Grain Choir";
        }

        case 2:   // FM bells: sparse pentatonic strikes
        {
            P.reset (512, 96, true);
            doc.timeBase.setBpm (90);
            auto& in = doc.instrument;
            in.type = ps::InstrumentType::MultiWave; in.mwMode = ps::MultiWaveMode::FM;
            in.osc[0] = { wave (ps::Wavetable::Preset::Sine), 0, 0.8f, 3.5f, 0 };
            in.osc[1] = { wave (ps::Wavetable::Preset::Sine), 0, 1.0f, 1.0f, 0 };
            in.osc[2] = { wave (ps::Wavetable::Preset::Sine), 0, 0.15f, 2.0f, 3 };
            in.modAmount = 0.35f; in.releaseMs = 1200.0f;
            const int pent[] = { 0, 3, 5, 7, 10 };
            for (int i = 0; i < 28; ++i)
            {
                int x = (int) (uni (rng) * 480);
                int m = 69 + pent[(size_t) (uni (rng) * 5)] + 12 * (int) (uni (rng) * 2.2f);
                P.note (x, 30, P.row (PresetPainter::midiHz (m)), 0.4f + 0.5f * uni (rng), uni (rng) * 2 - 1, 1, 9);
            }
            return "03 FM Bells";
        }

        case 3:   // Harmonic drone: partials of one fundamental fading in and out
        {
            P.reset (512, 48, true);
            doc.tuning.setType (ps::TuningType::Exponential);
            doc.tuning.masterHz = 220.0; doc.tuning.octaveOffset = -2;   // 55 Hz fundamental
            doc.timeBase.setDuration (16.0, 512);
            doc.instrument.table = wave (ps::Wavetable::Preset::Sine);
            doc.instrument.attackMs = 400.0f; doc.instrument.releaseMs = 800.0f;
            for (int h = 0; h < 24; ++h)
            {
                const float phase = uni (rng) * 6.28f, speed = 1.0f + uni (rng) * 3.0f, pan = uni (rng) * 1.6f - 0.8f;
                for (int x = 0; x < 512; ++x)
                {
                    float a = (0.75f / (1.0f + h * 0.25f)) * (0.55f + 0.45f * std::sin (phase + speed * 6.28f * x / 512.0f));
                    if (h > 0 && a < 0.12f) continue;
                    P.px (x, h, a, pan);
                }
            }
            for (size_t i = 0; i < 64; ++i) doc.ampMapCurve[i] = 0.5f - 0.25f * (float) i / 63.0f;
            return "04 Harmonic Drone";
        }

        case 4:   // Pulse arp: pulse-width oscillator, minor pentatonic 16ths over a bass
        {
            P.reset (512, 96, true);
            doc.timeBase.setBpm (124);
            auto& in = doc.instrument;
            in.type = ps::InstrumentType::MultiWave; in.mwMode = ps::MultiWaveMode::PulseWidth;
            in.osc[0] = { wave (ps::Wavetable::Preset::Saw), 2, 1.0f, 1.0f, 0 };
            in.osc[1] = { wave (ps::Wavetable::Preset::Saw), 2, 0.25f, 1.0f, 9 };
            in.osc[2] = { wave (ps::Wavetable::Preset::Sine), 0, 0.0f, 0.5f, 0 };
            in.modAmount = 0.6f; in.releaseMs = 60.0f;
            const int pattern[] = { 0, 7, 12, 15, 10, 7, 3, 7 };
            const int roots[] = { 57, 53, 55, 52 };
            for (int bar = 0; bar < 4; ++bar)
            {
                for (int s = 0; s < 16; ++s)
                    P.note (bar * 128 + s * 8, 7, P.row (PresetPainter::midiHz (roots[bar] + 12 + pattern[s % 8])), 0.6f, s % 2 ? 0.6f : -0.6f, 1, 4);
                for (int q = 0; q < 4; ++q)
                    P.note (bar * 128 + q * 32, 28, P.row (PresetPainter::midiHz (roots[bar] - 12)), 0.85f, 0, 1, 14);
            }
            return "05 Pulse Arp";
        }

        case 5:   // Detuned strings with a vibrato displacement (fine microtonal grid)
        {
            P.reset (512, 240, true);
            doc.tuning.setType (ps::TuningType::Micro8);       // 48 rows per octave
            doc.tuning.octaveOffset = -2;
            doc.timeBase.setBpm (60);
            auto& in = doc.instrument;
            in.type = ps::InstrumentType::MultiWave; in.mwMode = ps::MultiWaveMode::Parallel;
            in.osc[0] = { wave (ps::Wavetable::Preset::Saw), 2, 0.5f, 1.0f, 0 };
            in.osc[1] = { wave (ps::Wavetable::Preset::Saw), 2, 0.5f, 1.0f, 8 };
            in.osc[2] = { wave (ps::Wavetable::Preset::Saw), 2, 0.25f, 0.5f, -5 };
            in.attackMs = 350.0f; in.releaseMs = 900.0f;
            const int chords[2][4] = { { 48, 55, 60, 64 }, { 45, 52, 57, 60 } };
            for (int b = 0; b < 2; ++b)
                for (int k = 0; k < 4; ++k)
                    P.note (b * 256 + 4, 248, P.row (PresetPainter::midiHz (chords[b][k])), 0.45f, (k - 1.5f) / 2.0f, 30);
            ps::displace (doc.canvas.layers[0], { 0, 0, 512, 240 }, ps::makeDisplacementMap (ps::DisplacementMap::VibratoFast), 0, 1.2f, true);
            for (size_t i = 0; i < 64; ++i) doc.ampMapCurve[i] = 0.5f - 0.2f * (float) i / 63.0f;
            return "06 Vibrato Strings";
        }

        case 6:   // Endless glissando: octave-spaced rising lines, loudest in the middle register
        {
            P.reset (512, 192, false);
            doc.tuning.setType (ps::TuningType::Quartertones);   // 24 rows per octave, 8 octaves
            doc.tuning.octaveOffset = -3;
            doc.timeBase.setDuration (12.0, 512);
            doc.instrument.table = wave (ps::Wavetable::Preset::Sine);
            for (int x = 0; x < 512; ++x)
                for (int k = -1; k < 9; ++k)
                {
                    int r = k * 24 + (x * 24) / 512;
                    if (r < 0 || r >= 192) continue;
                    float pos = (float) r / 191.0f;
                    float a = 0.8f * std::exp (-std::pow ((pos - 0.5f) / 0.2f, 2.0f));
                    P.px (x, r, a, 0);
                }
            return "07 Endless Glissando";
        }

        case 7:   // Microtonal cluster: blurred band on a 48-step-per-octave grid
        {
            P.reset (512, 192, true);
            doc.tuning.setType (ps::TuningType::Micro8);
            doc.tuning.octaveOffset = -1;
            doc.timeBase.setDuration (10.0, 512);
            doc.instrument.table = wave (ps::Wavetable::Preset::Organ); doc.instrument.wavePreset = (int) ps::Wavetable::Preset::Organ;
            doc.instrument.attackMs = 600.0f; doc.instrument.releaseMs = 1500.0f;
            for (int x = 40; x < 470; ++x)
            {
                double centre = 90 + 30 * std::sin (x / 512.0 * 6.28);
                double width = 4 + 10 * std::sin (x / 512.0 * 3.14);
                for (int r = (int) (centre - width); r <= (int) (centre + width); ++r)
                    if (uni (rng) < 0.5f) P.px (x, r, 0.18f + 0.2f * uni (rng), uni (rng) * 2 - 1);
            }
            ps::ProcessContext ctx; ctx.tuning = &doc.tuning;
            ps::applyProcess (doc.canvas.layers[0], { 0, 0, 512, 192 }, ps::Process::BlurMore, ctx);
            return "08 Micro Cluster";
        }

        case 8:   // Phase-distortion bass line
        {
            P.reset (512, 72, true);
            doc.timeBase.setBpm (110);
            auto& in = doc.instrument;
            in.type = ps::InstrumentType::MultiWave; in.mwMode = ps::MultiWaveMode::PhaseDistortion;
            in.osc[0] = { wave (ps::Wavetable::Preset::Sine), 0, 1.0f, 1.0f, 0 };
            in.osc[1] = { wave (ps::Wavetable::Preset::Sine), 0, 0.5f, 0.5f, 0 };
            in.osc[2] = { wave (ps::Wavetable::Preset::Triangle), 1, 0.0f, 2.0f, 0 };
            in.modAmount = 0.75f; in.releaseMs = 40.0f;
            const int line[] = { 33, 33, 45, 33, 36, 33, 43, 31 };
            for (int i = 0; i < 32; ++i)
                P.note (i * 16, i % 4 == 3 ? 6 : 13, P.row (PresetPainter::midiHz (line[i % 8] + (i >= 16 ? 5 : 0))), 0.9f, 0, 1, 10);
            return "09 PD Bass";
        }

        case 9:   // Granular rain in a major scale
        default:
        {
            P.reset (512, 42, true);
            doc.tuning.setType (ps::TuningType::MajorScale);   // 7 rows per octave
            doc.tuning.octaveOffset = 0;
            doc.timeBase.setDuration (12.0, 512);
            auto& in = doc.instrument;
            in.type = ps::InstrumentType::GrainSynth; in.grainShape = ps::GrainShape::Unbalanced;
            in.formant = 6.0f; in.bandwidth = 0.15f; in.releaseMs = 300.0f;
            in.table = wave (ps::Wavetable::Preset::Triangle); in.wavePreset = (int) ps::Wavetable::Preset::Triangle;
            for (int i = 0; i < 260; ++i)
            {
                int x = (int) (uni (rng) * 505);
                int r = 7 + (int) (uni (rng) * 30);
                P.note (x, 6, r, 0.25f + 0.6f * uni (rng), uni (rng) * 2 - 1, 1, 2);
            }
            return "10 Granular Rain";
        }
    }
}

int PresetLibrary::installFactoryPresets (bool overwrite)
{
    auto folder = root.getChildFile (factoryName);
    folder.createDirectory();
    int written = 0;
    for (int i = 0; i < numFactoryPresets(); ++i)
    {
        Document d;
        auto name = buildFactoryPreset (i, d);
        auto f = folder.getChildFile (name + ".pxs");
        if (f.existsAsFile() && ! overwrite) continue;
        juce::String err;
        if (d.saveProject (f, err)) ++written;
    }
    return written;
}
