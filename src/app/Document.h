// Application document: the sound picture plus its playback settings,
// undo history and file I/O.
#pragma once
#include <JuceHeader.h>
#include "Canvas.h"
#include "Tuning.h"
#include "ImageSynth.h"
#include "Wavetable.h"
#include "Processes.h"
#include "Painter.h"
#include "Analyzer.h"

class Document : public juce::ChangeBroadcaster
{
public:
    Document();

    ps::Canvas canvas { 512, 96, true };
    ps::Tuning tuning;
    ps::TimeBase timeBase;
    ps::Instrument instrument;

    // Amplitude Map: gain curve over pixel height (64 points, 0.5 = unchanged) + overall gain (1 = 100%)
    std::vector<float> ampMapCurve = std::vector<float> (64, 0.5f);
    float ampMapGain = 1.0f;
    bool ampMapEnabled = true;                // what the rows play (WaveSynth, GrainSynth, MultiWave, Sampler, MultiSampler)
    ps::PhaseMode phaseMode = ps::PhaseMode::LargeStereo;
    float rampMs = 4.0f;
    float level = 0.25f;
    ps::Rect selection { 0, 0, 0, 0 };        // empty = whole picture
    juce::File file;
    juce::String comments;

    ps::Rect targetRect() const;              // selection or everything
    ps::Layer* activeLayerPtr();              // nullptr when the grid layer is active

    // Undo (snapshot based)
    void pushUndo();
    bool undo();
    bool redo();
    bool canUndo() const { return ! undoStack.empty(); }
    bool canRedo() const { return ! redoStack.empty(); }
    void clearHistory() { undoStack.clear(); redoStack.clear(); }

    // Notify listeners that the picture (and therefore the sound) changed.
    void changed() { ++revision; sendChangeMessage(); }
    int revision = 0;

    std::shared_ptr<ps::Score> buildScore() const;

    // Operations
    void loadDemo();
    void loadDemoFilter();                    // Image Filter room example: a sweeping resonant band
    void makePassThroughFilter (int w, int h);  // 50 % grey everywhere = the sound passes unchanged
    void applyDisplacement (const ps::Plane& map, float amountX, float amountY, bool antiAlias);                          // the built-in demo picture
    void applyProcess (ps::Process p);
    void drawDefaultGrid (bool clearFirst);
    void drawOctavesGrid();
    void echoToGrid (bool allOctaves);
    void resizeCanvas (int w, int h, bool scale);
    void setStereo (bool s);
    void setWavetable (const std::vector<float>& cycle, int presetIndex);   // WaveSynth / GrainSynth table

    // Samples (Sampler / MultiSampler). Up to 60 s each; stored inside the project.
    bool loadSample (const juce::File& f, int zoneIndex, juce::String& error);  // zoneIndex -1 = append a zone
    int addSamples (const juce::Array<juce::File>& files, juce::String& error);  // MultiSampler: notes from file names
    std::shared_ptr<ps::SampleData> readSample (const juce::File& f, juce::String& error);

    // Clipboard
    void copySelection();
    void cutSelection();
    void paste (ps::TransferMode mode);
    bool hasClipboard() const { return clipboard.width() > 0; }

    // Serialisation (projects and plugin state)
    static std::unique_ptr<juce::XmlElement> instrumentToXml (const ps::Instrument&);
    static ps::Instrument instrumentFromXml (const juce::XmlElement&);
    std::unique_ptr<juce::XmlElement> createXml() const;
    bool restoreFromXml (const juce::XmlElement& xml, juce::String& error, bool undoable);

    // Files
    bool saveProject (const juce::File& f, juce::String& error);
    bool loadProject (const juce::File& f, juce::String& error);
    bool importImage (const juce::File& f, juce::String& error);
    bool exportImage (const juce::File& f, juce::String& error) const;
    bool analyzeSoundFile (const juce::File& f, bool toGrid, juce::String& error);
    bool renderToFile (const juce::File& f, bool normalise, int loops, juce::String& error, double sampleRate = 44100.0);
    bool loadScl (const juce::File& f, juce::String& error);
    bool saveScl (const juce::File& f, juce::String& error) const;

    juce::AudioFormatManager formats;

private:
    struct Snapshot { ps::Canvas canvas; ps::TimeBase tb; };
    std::vector<Snapshot> undoStack, redoStack;
    ps::Layer clipboard;
};
