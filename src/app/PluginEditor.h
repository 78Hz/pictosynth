#pragma once
#include <JuceHeader.h>
#include "PluginProcessor.h"
#include "MainComponent.h"

// Two rooms in tabs: the Image Synth (paint sound) and the Image Filter
// (a picture as a moving equaliser on a sound file).
class PictosynthEditor : public juce::AudioProcessorEditor
{
public:
    explicit PictosynthEditor (PictosynthProcessor& p)
        : AudioProcessorEditor (p), proc (p),
          synthRoom (p, MainComponent::Room::Synth), filterRoom (p, MainComponent::Room::Filter)
    {
        const int w = p.editorWidth, h = p.editorHeight;   // read first: resized() below overwrites them
        const juce::Colour tabCol (0xff2a2e35);
        tabs.addTab ("Image Synth", tabCol, &synthRoom, false);
        tabs.addTab ("Image Filter", tabCol, &filterRoom, false);
        tabs.setTabBarDepth (26);
        tabs.setOutline (0);
        tabs.setCurrentTabIndex (juce::jlimit (0, 1, p.editorRoom), false);
        addAndMakeVisible (tabs);
        setResizable (true, true);
        setResizeLimits (900, 600, 6000, 4000);
        setSize (juce::jlimit (900, 6000, w), juce::jlimit (600, 4000, h));
        setWantsKeyboardFocus (false);
    }

    void resized() override
    {
        tabs.setBounds (getLocalBounds());
        proc.editorWidth = getWidth();
        proc.editorHeight = getHeight();
    }

    MainComponent& getMain() { return synthRoom; }
    MainComponent& getFilterRoom() { return filterRoom; }
    void showRoom (int index) { tabs.setCurrentTabIndex (index); }

private:
    struct Tabs : juce::TabbedComponent
    {
        explicit Tabs (PictosynthEditor& e) : TabbedComponent (juce::TabbedButtonBar::TabsAtTop), editor (e) {}
        void currentTabChanged (int index, const juce::String&) override
        {
            editor.proc.editorRoom = index;
            if (auto* c = getCurrentContentComponent()) c->grabKeyboardFocus();
        }
        PictosynthEditor& editor;
    };

    PictosynthProcessor& proc;
    MainComponent synthRoom, filterRoom;
    Tabs tabs { *this };
};
