#pragma once
#include <JuceHeader.h>
#include "Document.h"
#include "CanvasView.h"
#include "Panels.h"
#include "PresetLibrary.h"

class PictosynthProcessor;

class MainComponent : public juce::Component,
                      public juce::MenuBarModel,
                      private juce::ChangeListener,
                      private juce::Timer
{
public:
    enum class Room { Synth, Filter };
    explicit MainComponent (PictosynthProcessor& p, Room room = Room::Synth);
    Room getRoom() const { return room; }
    ~MainComponent() override;

    void resized() override;
    void paint (juce::Graphics&) override;
    bool keyPressed (const juce::KeyPress&) override;

    // MenuBarModel
    juce::StringArray getMenuBarNames() override;
    juce::PopupMenu getMenuForIndex (int index, const juce::String& name) override;
    void menuItemSelected (int id, int topLevelMenuIndex) override;

    void loadDemo();
    std::function<void (const juce::String&)> onTitleChanged;
    bool openFile (const juce::File& f);

    void fitZoom();

private:
    void changeListenerCallback (juce::ChangeBroadcaster*) override;
    void timerCallback() override;

    void togglePlay();
    void startPlay();
    void stopPlay();
    void soundSettingsChanged();
    void setZoom (float zx, float zy, juce::Point<int> anchor = { -1, -1 });
    void setStatus (const juce::String& s);
    void updateTitle();
    void showError (const juce::String& title, const juce::String& msg);

    // file actions
    void newPicture();
    void openProject();
    void saveProject (bool saveAs);
    void importImage();
    void exportImage();
    void analyzeSound (bool toGrid);
    void renderToDisk();
    void loadScl();
    void saveScl();
    void showAudioSettings();
    void nudgeSelection (int dx, int dy);

    PictosynthProcessor& proc;
    const Room room;
    Document& doc;
    bool isFilter() const { return room == Room::Filter; }
    void loadFilterSource();
    void renderFilter();
    void applyFilter();
    void batchFilter();
    void updateSourceInfo();
    const void* shownSource = nullptr;     // filter source the panel currently describes
    CanvasView canvasView;
    juce::Viewport viewport;
    ToolPanel tools;
    SettingsPanel settings;
    juce::Viewport settingsViewport, toolsViewport;

    juce::TextButton playBtn { "Play" }, stopBtn { "Stop" }, renderBtn { "Render WAV..." },
                     analyzeBtn { "Analyze sound..." }, zoomIn { "+" }, zoomOut { "-" }, zoomFit { "Fit" };
    juce::ToggleButton loopBtn { "Loop" };
    juce::Slider volume;
    juce::ComboBox modeBox, presetBox;
    juce::TextButton prevPreset { "<" }, nextPreset { ">" };
    PresetLibrary presets;
    juce::ScopedMessageBox messageBox;
    void refreshPresetBox();
    void loadPreset (const juce::File& f);
    void stepPreset (int delta);
    void addPreset();
    void deletePreset();
    juce::PopupMenu presetsMenu();
    std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> loopAttach;
    std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> volumeAttach;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ComboBoxAttachment> modeAttach;
    juce::Label statusLabel, posLabel;
    juce::MenuBarComponent menuBar { this };
    std::unique_ptr<juce::FileChooser> chooser;
    juce::Component::SafePointer<juce::DialogWindow> displaceWindow;

    bool scoreDirty = true;
    int lastRevision = -1;
    float meterValue = 0;
    juce::Rectangle<int> meterArea;
    int fitKey = 0;   // Fit-to-scale: selected key
};
