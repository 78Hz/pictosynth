#pragma once
#include <JuceHeader.h>
#include "PluginProcessor.h"
#include "MainComponent.h"

class PictosynthEditor : public juce::AudioProcessorEditor
{
public:
    explicit PictosynthEditor (PictosynthProcessor& p)
        : AudioProcessorEditor (p), proc (p), main (p)
    {
        const int w = p.editorWidth, h = p.editorHeight;   // read first: resized() below overwrites them
        addAndMakeVisible (main);
        setResizable (true, true);
        setResizeLimits (900, 600, 6000, 4000);
        setSize (juce::jlimit (900, 6000, w), juce::jlimit (600, 4000, h));
        setWantsKeyboardFocus (false);
    }

    void resized() override
    {
        main.setBounds (getLocalBounds());
        proc.editorWidth = getWidth();
        proc.editorHeight = getHeight();
    }

    MainComponent& getMain() { return main; }

private:
    PictosynthProcessor& proc;
    MainComponent main;
};
