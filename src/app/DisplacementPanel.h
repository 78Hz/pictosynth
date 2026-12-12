// "Displacement Map" tool window: bend the picture with a grey map.
#pragma once
#include <JuceHeader.h>
#include "Document.h"
#include "Panels.h"

class DisplacementPanel : public juce::Component
{
public:
    explicit DisplacementPanel (Document& d);
    void resized() override;
    void paint (juce::Graphics&) override;

private:
    void updateMap();
    Document& doc;
    juce::ComboBox source;
    juce::TextButton loadBtn { "Image file..." }, applyBtn { "Apply" };
    LabeledSlider amountX { "Time px", 0, 128, 0.1 }, amountY { "Pitch px", 0, 128, 0.1 };
    juce::ToggleButton antiAlias { "Anti-alias (smooth bends)" };
    juce::Label help;
    ps::Plane map, fileMap;
    juce::Image preview;
    juce::Rectangle<int> previewArea;
    std::unique_ptr<juce::FileChooser> chooser;
};
