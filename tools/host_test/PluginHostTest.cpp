// Minimal "DAW" that loads the built VST3 / LV2 (/ AU on macOS) plug-ins through
// JUCE's hosting code and checks they behave: scan, instantiate, parameters,
// MIDI playback with correct pitch, state round trip, editor creation.
//
//   pictosynth_host_test <plugin path> [state file from `Pictosynth --export-state`]
#include <JuceHeader.h>
#include <complex>

#if defined(__GNUC__)
 #pragma GCC diagnostic ignored "-Wfloat-equal"
#endif

static int fails = 0;
static void expect (bool ok, const juce::String& what)
{
    std::printf ("%s  %s\n", ok ? "PASS" : "FAIL", what.toRawUTF8());
    if (! ok) ++fails;
}

static double peakHz (const std::vector<float>& x, double sr)
{
    size_t n = 1; while (n < x.size()) n <<= 1;
    std::vector<std::complex<double>> a (n);
    for (size_t i = 0; i < x.size(); ++i) a[i] = x[i] * (0.5 - 0.5 * std::cos (2 * juce::MathConstants<double>::pi * (double) i / (double) (x.size() - 1)));
    juce::dsp::FFT fft ((int) std::log2 ((double) n));
    std::vector<std::complex<float>> in (n), out (n);
    for (size_t i = 0; i < n; ++i) in[i] = { (float) a[i].real(), 0.0f };
    fft.perform (in.data(), out.data(), false);
    size_t best = 1;
    for (size_t k = 1; k < n / 2; ++k) if (std::abs (out[k]) > std::abs (out[best])) best = k;
    return (double) best * sr / (double) n;
}

int main (int argc, char** argv)
{
    if (argc < 2) { std::printf ("usage: %s <plugin> [state]\n", argv[0]); return 2; }
    juce::ScopedJuceInitialiser_GUI juceInit;
    const juce::String path = juce::File::getCurrentWorkingDirectory().getChildFile (argv[1]).getFullPathName();

    juce::AudioPluginFormatManager fm;
    juce::addDefaultFormatsToManager (fm);
    juce::OwnedArray<juce::PluginDescription> types;
    juce::AudioPluginFormat* format = nullptr;
    for (auto* f : fm.getFormats())
    {
        juce::String id = path;
        if (f->getName() == "LV2")
        {
            // LV2 plug-ins are identified by URI; scan the bundle's folder.
            juce::FileSearchPath sp (juce::File (path).getParentDirectory().getFullPathName());
            for (auto& uri : f->searchPathsForPlugins (sp, false, true))
                f->findAllTypesForFile (types, uri);
            if (! types.isEmpty()) { format = f; break; }
            continue;
        }
        if (! f->fileMightContainThisPluginType (path)) continue;
        f->findAllTypesForFile (types, id);
        if (! types.isEmpty()) { format = f; break; }
    }
    expect (format != nullptr && ! types.isEmpty(), "scan finds the plug-in in " + path);
    if (types.isEmpty()) return 1;

    auto desc = *types[0];
    std::printf ("      format %s, name '%s', manufacturer '%s', instrument %d, version %s\n",
                 desc.pluginFormatName.toRawUTF8(), desc.name.toRawUTF8(), desc.manufacturerName.toRawUTF8(),
                 (int) desc.isInstrument, desc.version.toRawUTF8());
    expect (desc.name == "Pictosynth" && desc.isInstrument, "described as the Pictosynth instrument");

    const double sr = 48000.0;
    const int bs = 512;
    juce::String err;
    auto plugin = fm.createPluginInstance (desc, sr, bs, err);
    expect (plugin != nullptr, "instantiates" + (err.isNotEmpty() ? " (" + err + ")" : juce::String()));
    if (! plugin) return 1;

    auto& params = plugin->getParameters();
    juce::StringArray names;
    for (auto* p : params) if (names.size() < 12) names.add (p->getName (64));
    std::printf ("      %d parameters (first 12): %s\n", params.size(), names.joinIntoString (", ").toRawUTF8());
    expect (params.size() >= 9 && names.contains ("Playback Mode") && names.contains ("Transpose"), "exposes automatable parameters");

    expect (plugin->getTotalNumOutputChannels() == 2 && plugin->acceptsMidi(), "stereo output and MIDI input");

    // Load the demo picture state (MIDI-notes mode) if supplied
    if (argc > 2 && desc.pluginFormatName != "LV2")   // LV2 hosts exchange state as Turtle, not raw blobs
    {
        juce::MemoryBlock mb;
        juce::File (juce::File::getCurrentWorkingDirectory().getChildFile (argv[2])).loadFileAsData (mb);
        plugin->setStateInformation (mb.getData(), (int) mb.getSize());
        expect (mb.getSize() > 100, "loads a saved Pictosynth state");
    }

    plugin->setPlayConfigDetails (0, 2, sr, bs);
    plugin->prepareToPlay (sr, bs);
    juce::AudioBuffer<float> buf (2, bs);
    juce::MidiBuffer midi;

    // Silence before any note
    plugin->processBlock (buf, midi);
    expect (buf.getMagnitude (0, bs) == 0.0f, "silent until a note arrives");

    // Hold a note for ~1.5 s: the demo picture should play (bass + chords)
    midi.addEvent (juce::MidiMessage::noteOn (1, 60, (juce::uint8) 110), 0);
    double energy = 0;
    std::vector<float> rec;
    for (int i = 0; i < (int) (1.5 * sr / bs); ++i)
    {
        plugin->processBlock (buf, midi);
        midi.clear();
        energy += buf.getRMSLevel (0, 0, bs) + buf.getRMSLevel (1, 0, bs);
        rec.insert (rec.end(), buf.getReadPointer (0), buf.getReadPointer (0) + bs);
    }
    bool finite = true;
    for (float v : rec) finite &= std::isfinite (v) && std::abs (v) <= 1.0f;
    expect (energy > 1.0 && finite, "note-on produces audio in range (energy " + juce::String (energy, 2) + ")");

    // Pitch check: demo bar 1 bass is A at 110 Hz (row 12 = 2 octaves below A2 + 12) -> dominant 110 Hz
    double f = peakHz (rec, sr);
    std::printf ("      dominant frequency at root note: %.1f Hz\n", f);
    expect (std::abs (f - 110.0) < 2.0 || std::abs (f - 220.0) < 2.0, "plays the picture at its painted pitch");

    midi.addEvent (juce::MidiMessage::noteOff (1, 60), 0);
    for (int i = 0; i < 20; ++i) { plugin->processBlock (buf, midi); midi.clear(); }
    expect (buf.getMagnitude (0, bs) == 0.0f, "note-off ends the sound");

    // Transposed note: +12 semitones doubles the dominant frequency
    midi.addEvent (juce::MidiMessage::noteOn (1, 72, (juce::uint8) 110), 0);
    rec.clear();
    for (int i = 0; i < (int) (1.5 * sr / bs); ++i)
    {
        plugin->processBlock (buf, midi);
        midi.clear();
        rec.insert (rec.end(), buf.getReadPointer (0), buf.getReadPointer (0) + bs);
    }
    double f2 = peakHz (rec, sr);
    std::printf ("      dominant frequency at root + 12: %.1f Hz\n", f2);
    expect (std::abs (f2 / f - 2.0) < 0.03, "MIDI note transposes the picture");
    midi.addEvent (juce::MidiMessage::allNotesOff (1), 0);
    for (int i = 0; i < 20; ++i) { plugin->processBlock (buf, midi); midi.clear(); }

    // Parameter automation through the host API
    for (auto* p : params)
        if (p->getName (64) == "Transpose") p->setValueNotifyingHost ((12.0f + 48.0f) / 96.0f);   // range -48..48
    midi.addEvent (juce::MidiMessage::noteOn (1, 60, (juce::uint8) 110), 0);
    rec.clear();
    for (int i = 0; i < (int) (1.5 * sr / bs); ++i)
    {
        plugin->processBlock (buf, midi);
        midi.clear();
        rec.insert (rec.end(), buf.getReadPointer (0), buf.getReadPointer (0) + bs);
    }
    double f3 = peakHz (rec, sr);
    expect (std::abs (f3 / f - 2.0) < 0.03, "Transpose parameter set by the host takes effect (" + juce::String (f3, 1) + " Hz)");
    midi.addEvent (juce::MidiMessage::allNotesOff (1), 0);
    for (int i = 0; i < 20; ++i) { plugin->processBlock (buf, midi); midi.clear(); }

    // State round trip through the host
    juce::MemoryBlock state;
    plugin->getStateInformation (state);
    plugin->setStateInformation (state.getData(), (int) state.getSize());
    juce::MemoryBlock state2;
    plugin->getStateInformation (state2);
    expect (state.getSize() > 100 && std::abs ((long) state.getSize() - (long) state2.getSize()) < 64, "state save / restore round trip");

    // Sample-rate change and an odd block size
    plugin->releaseResources();
    plugin->setPlayConfigDetails (0, 2, 96000.0, 37);
    plugin->prepareToPlay (96000.0, 37);
    juce::AudioBuffer<float> odd (2, 37);
    midi.addEvent (juce::MidiMessage::noteOn (1, 64, (juce::uint8) 90), 3);
    bool ok = true; float mag = 0;
    for (int b = 0; b < 400; ++b)
    {
        plugin->processBlock (odd, midi);
        midi.clear();
        for (int c = 0; c < 2; ++c) for (int i = 0; i < 37; ++i) ok &= std::isfinite (odd.getSample (c, i));
        mag = std::max (mag, odd.getMagnitude (0, 37));
    }
    expect (ok && mag > 0.0f, "survives a sample-rate change (96 kHz) and 37-sample blocks");

    // Editor
    if (juce::Desktop::getInstance().getDisplays().displays.size() > 0)
    {
        std::unique_ptr<juce::AudioProcessorEditor> ed (plugin->createEditorAndMakeActive());
        expect (ed != nullptr && ed->getWidth() >= 900 && ed->getHeight() >= 600,
                "editor opens (" + (ed ? juce::String (ed->getWidth()) + "x" + juce::String (ed->getHeight()) : juce::String ("none")) + ")");
        if (ed) plugin->editorBeingDeleted (ed.get());
    }

    plugin->releaseResources();
    plugin.reset();
    std::printf ("%s (%d failures)\n", fails ? "HOST TEST FAILED" : "HOST TEST OK", fails);
    return fails ? 1 : 0;
}
