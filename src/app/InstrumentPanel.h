// Instrument editor: type, common settings and the controls for each instrument.
#pragma once
#include <JuceHeader.h>
#include "Document.h"
#include "Panels.h"

class SampleView : public juce::Component
{
public:
    void setSample (std::shared_ptr<const ps::SampleData> s, int crossfadeSamples, bool showNatural);
    void paint (juce::Graphics&) override;
private:
    std::shared_ptr<const ps::SampleData> sample;
    int xf = 0; bool natural = false;
};

class InstrumentPanel : public juce::Component, private juce::ListBoxModel
{
public:
    explicit InstrumentPanel (Document& d);
    ~InstrumentPanel() override;

    void refresh();                      // pull values from the document
    int getIdealHeight();                // height needed for the current instrument type
    void resized() override;
    void paint (juce::Graphics&) override;

    std::function<void()> onChanged;      // sound changed: rebuild the score
    std::function<void()> onLayoutChanged;

private:
    int layout (bool apply);
    void edit (const std::function<void (ps::Instrument&)>& fn);
    void chooseSamples (bool multi, int replaceZone);
    int selectedZone() const;

    // ListBoxModel (MultiSampler zones)
    int getNumRows() override;
    void paintListBoxItem (int row, juce::Graphics&, int w, int h, bool selected) override;
    void selectedRowsChanged (int lastRowSelected) override;

    Document& doc;
    bool updating = false;
    std::unique_ptr<juce::FileChooser> chooser;

    juce::ComboBox typeBox;
    LabeledSlider gain { "Gain %", 0, 400, 1 }, attack { "Attack ms", 0, 2000, 0.1 }, release { "Release ms", 0, 4000, 0.1 };

    // wavetable (WaveSynth, GrainSynth)
    juce::ComboBox waveBox, phaseBox;
    WavetableEditor waveEditor;
    juce::TextButton normBtn { "Norm" }, revBtn { "Rev" }, lpBtn { "LP" }, hpBtn { "HP" }, joinBtn { "Join" };

    // GrainSynth
    juce::ComboBox grainShapeBox;
    LabeledSlider formant { "Formant x", 0.25, 16, 0.01 }, bandwidth { "Grain len", 0.02, 1, 0.01 },
                  sweepOct { "Sweep oct", -4, 4, 0.01 }, sweepMs { "Sweep ms", 1, 5000, 1 };

    // MultiWave
    juce::ComboBox mwModeBox;
    juce::ComboBox oscWave[3];
    LabeledSlider oscLevel[3] { { "A level", 0, 1, 0.01 }, { "B level", 0, 1, 0.01 }, { "C level", 0, 1, 0.01 } };
    LabeledSlider oscRatio[3] { { "A pitch %", 25, 800, 0.1 }, { "B pitch %", 25, 800, 0.1 }, { "C pitch %", 25, 800, 0.1 } };
    LabeledSlider oscDetune[3] { { "A detune c", -100, 100, 0.1 }, { "B detune c", -100, 100, 0.1 }, { "C detune c", -100, 100, 0.1 } };
    LabeledSlider modAmount { "Mod amt", 0, 1, 0.001 }, abAttack { "AB att ms", 1, 4000, 1 };

    // Sampler / MultiSampler
    juce::TextButton loadBtn { "Load sample..." }, addBtn { "Add..." }, replaceBtn { "Replace..." },
                     removeBtn { "Remove" }, autoBtn { "Auto ranges" };
    juce::Label sampleInfo;
    juce::ListBox zoneList { "Zones", this };
    LabeledSlider rootNote { "Base pitch", 0, 127, 1 }, lowNote { "Low key", 0, 127, 1 }, highNote { "High key", 0, 127, 1 };
    juce::ComboBox loopBox;
    LabeledSlider crossfade { "X-fade ms", 1, 2000, 1 };
    SampleView sampleView;
};
