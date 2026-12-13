// Side panels: brush tools (left) and picture/tuning/tempo/instrument settings (right).
#pragma once
#include <JuceHeader.h>
#include "Document.h"
#include "CanvasView.h"

// ------------------------------------------------------------ wavetable ----
class WavetableEditor : public juce::Component
{
public:
    std::function<void (const std::vector<float>&)> onEdited;
    void setCycle (const std::vector<float>& c) { cycle = c; repaint(); }
    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
private:
    void drawAt (juce::Point<float> p);
    std::vector<float> cycle;
    juce::Point<float> last;
};

// -------------------------------------------------------- amplitude map ----
// x = pixel height (left = bottom row, right = top row), y = gain (middle = unchanged)
class AmplitudeMapEditor : public juce::Component, public juce::SettableTooltipClient
{
public:
    std::function<void (const std::vector<float>&)> onEdited;
    void setCurve (const std::vector<float>& c) { curve = c; repaint(); }
    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void mouseDoubleClick (const juce::MouseEvent&) override;
private:
    void drawAt (juce::Point<float> p);
    std::vector<float> curve = std::vector<float> (64, 0.5f);
    juce::Point<float> last;
};

// -------------------------------------------------------------- helpers ----
struct LabeledSlider : public juce::Component
{
    LabeledSlider (const juce::String& name, double lo, double hi, double step);
    void resized() override;
    juce::Label label;
    juce::Slider slider;
};

// ------------------------------------------------------------ tool panel ----
class ToolPanel : public juce::Component
{
public:
    ToolPanel (Document& d, CanvasView& v);
    void resized() override;
    void paint (juce::Graphics&) override;
    void refreshLayers();
    void setColourFromPick (float r, float g);
    void selectBrush (int index);          // index = BrushType or NumBrushes for Select
    std::function<void()> onLayersChanged;

private:
    void syncBrush();
    Document& doc;
    CanvasView& view;
    juce::OwnedArray<juce::TextButton> toolButtons;
    juce::ComboBox modeBox, transferBox, layerBox;
    LabeledSlider width { "Width", 1, 128, 1 }, height { "Height", 1, 64, 1 },
                  brightness { "Bright", 0, 1, 0.01 }, pan { "Pan L-R", -1, 1, 0.01 },
                  filterGain { "Filter x", 0, 2, 0.01 }, gridX { "Grid X", 1, 256, 1 },
                  gridY { "Grid Y", 1, 64, 1 }, repeat { "Repeat", 1, 1024, 1 };
    juce::ToggleButton snap { "Tool grid" }, layerVisible { "Visible" };
    juce::TextButton newLayer { "New" }, dupLayer { "Dup" }, mergeLayer { "Merge" }, delLayer { "Del" };
    juce::Rectangle<int> swatch;
};

class InstrumentPanel;

// -------------------------------------------------------- settings panel ----
class SettingsPanel : public juce::Component
{
public:
    SettingsPanel (Document& d, juce::AudioProcessorValueTreeState& params, bool filterRoom = false);
    // Image Filter room
    std::function<void()> onLoadSource, onRenderFilter, onApplyFilter, onBatchFilter;
    void setSourceInfo (const juce::String& s) { sourceInfo.setText (s, juce::dontSendNotification); }
    ~SettingsPanel() override;
    void resized() override;
    int getIdealHeight();
    std::function<void()> onLayoutChanged;
    void paint (juce::Graphics&) override;
    void refresh();                        // pull values from the document

    std::function<void()> onSoundSettingsChanged;   // tuning/tempo/instrument: rebuild score
    std::function<void()> onPictureResized;
    std::function<void()> onLoadScl;

private:
    void tempoEdited (int which);
    Document& doc;
    bool updating = false;
    juce::ComboBox tuningBox;
    juce::TextButton loadScl { "Load .scl..." };
    LabeledSlider master { "Master", 9, 129, 1 }, octave { "Bottom oct", -8, 0, 1 };
    juce::Label sizeLabel;
    juce::TextEditor widthEd, heightEd;
    juce::ToggleButton scaleToggle { "Scale" }, stereoToggle { "Stereo" };
    juce::TextButton applySize { "Apply size" };
    LabeledSlider bpm { "BPM", 10, 600, 0.01 }, ppb { "Px/beat", 1, 256, 1 }, bpmBeats { "Beats/bar", 1, 16, 1 },
                  spp { "SPP", 1, 100000, 0.01 }, duration { "Seconds", 0.05, 900, 0.001 };
    std::unique_ptr<InstrumentPanel> instrumentPanel;
    AmplitudeMapEditor ampMap;
    juce::ToggleButton ampMapOn { "On" };
    juce::TextButton ampMapFlat { "Flat" }, ampMapTilt { "Tilt" };
    LabeledSlider ampGain { "Gain %", 0, 400, 1 };
    int lastIdealHeight = -1;
    int layout (bool apply);
    LabeledSlider ramp { "Declick ms", 0.1, 50, 0.1 }, level { "Level", 0.01, 1, 0.01 },
                  transpose { "Transpose", -48, 48, 1 }, root { "Root note", 0, 127, 1 },
                  voices { "Voices", 1, 8, 1 }, release { "Release ms", 1, 4000, 0.1 };
    juce::OwnedArray<juce::AudioProcessorValueTreeState::SliderAttachment> attachments;
    juce::Array<int> headerYs;
    juce::StringArray headerNames;
    bool filterRoom = false;
    juce::Label sourceInfo, filterHelp;
    juce::TextButton loadSourceBtn { "Load sound..." }, renderFilterBtn { "Render to file..." },
                     applyFilterBtn { "Apply to sound" }, batchFilterBtn { "Process folder..." };
};
