// Pictosynth as an AudioProcessor: the same engine runs as a standalone app
// (with ASIO/CoreAudio/WASAPI/ALSA/JACK devices) and as VST3/AU/AUv3/AAX/LV2/CLAP.
//
// Playback modes
//   Free       - the Play button plays the picture (standalone default)
//   Host sync  - the picture follows the host timeline and tempo (pixels per beat)
//   MIDI notes - each note plays the picture, transposed relative to the root note
#pragma once
#include <JuceHeader.h>
#include "Document.h"
#include "ImageSynth.h"
#include "ImageFilter.h"
#include <mutex>
#include <atomic>
#include <deque>
#include <array>

class PictosynthProcessor : public juce::AudioProcessor,
                            private juce::ChangeListener
{
public:
    enum class Mode { Free = 0, HostSync, MidiNotes };
    static constexpr int maxVoices = 8;

    PictosynthProcessor();
    ~PictosynthProcessor() override;

    // ---- AudioProcessor
    void prepareToPlay (double sampleRate, int samplesPerBlock) override;
    void releaseResources() override {}
    bool isBusesLayoutSupported (const BusesLayout&) const override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    using AudioProcessor::processBlock;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }

    const juce::String getName() const override { return JucePlugin_Name; }
    bool acceptsMidi() const override { return true; }
    bool producesMidi() const override { return false; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override { return 2.0; }

    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return "Default"; }
    void changeProgramName (int, const juce::String&) override {}

    void getStateInformation (juce::MemoryBlock&) override;
    void setStateInformation (const void*, int) override;

    // ---- message-thread API (used by the editor)
    Document doc;
    juce::AudioProcessorValueTreeState params;

    void updateScore();                       // rebuild the picture snapshot for the audio thread
    void updateSynthSettings();               // phase mode etc. from the document
    void setPlayRange (int startColumn, int endColumn);   // -1 end = whole picture
    void play (double fromColumn);            // internal transport
    void stop();
    bool isPlaying() const { return sounding.load(); }
    double positionColumns() const { return position.load(); }
    float meterLevel() const { return meter.load(); }
    Mode getMode() const;
    void syncDocFromParams();                 // before saving a project / rendering
    void syncParamsFromDoc();                 // after loading a project

    int editorWidth = 1320, editorHeight = 840;
    int editorRoom = 0;                        // 0 = Image Synth, 1 = Image Filter

    // ---- Image Filter room (message thread)
    Document filterDoc;                        // the filter picture: 50 % grey = pass-through
    struct FilterSource
    {
        juce::File file;
        double sampleRate = 44100.0;
        std::vector<float> left, right;        // right empty = mono
        int length() const { return (int) left.size(); }
    };
    std::shared_ptr<const FilterSource> getFilterSource() const { return filterSource; }
    bool loadFilterSource (const juce::File& f, juce::String& error);
    void setFilterSource (std::shared_ptr<const FilterSource> s);
    void updateFilterPicture();
    void playFilter (double fromColumn);
    void stopFilter();
    bool isFilterPlaying() const { return filterSounding.load(); }
    double filterPositionColumns() const;      // in picture columns
    bool renderFilterToFile (const juce::File& out, juce::String& error);
    bool applyFilterToSource (juce::String& error);
    int processFolder (const juce::File& folder, juce::String& error);   // returns files written
    std::shared_ptr<FilterSource> filterSourceSamples (std::shared_ptr<const FilterSource> s) const;  // filtered copy

    static juce::AudioProcessorValueTreeState::ParameterLayout createLayout (bool standalone);

private:
    void changeListenerCallback (juce::ChangeBroadcaster*) override;
    void renderSegment (float* L, float* R, int n, double pitchBase, float level, float declick, bool loop);
    void renderFilterPreview (float* L, float* R, int n);
    void handleMidi (const juce::MidiMessage&, double pitchBase, float level, float declick, float releaseMs, bool loop);

    struct Voice
    {
        ps::ImageSynth synth;
        int note = -1;
        bool active = false;
        float velocity = 1.0f;
        juce::uint64 order = 0;
    };

    // audio-thread state
    ps::ImageSynth transport;
    bool transportPlaying = false;
    std::array<Voice, maxVoices> voices;
    juce::uint64 voiceCounter = 0;
    int rangeStart = 0, rangeEnd = -1;
    bool hostWasPlaying = false;
    std::vector<float> tmpL, tmpR, mixL, mixR;
    double currentSampleRate = 44100.0;

    // hand-over from the message thread (audio thread only try-locks)
    std::mutex handover;
    std::shared_ptr<const ps::Score> pendingScore;
    bool hasPendingScore = false;
    std::deque<std::shared_ptr<const ps::Score>> keepAlive;
    struct Pending { bool valid = false, play = false; double from = 0; } pendingTransport;
    bool pendingRangeValid = false; int pendingStart = 0, pendingEnd = -1;
    bool pendingPhaseValid = false; ps::PhaseMode pendingPhase = ps::PhaseMode::LargeStereo;

    // Image Filter preview (audio thread state + hand-over)
    std::shared_ptr<const FilterSource> filterSource;                 // message thread
    std::deque<std::shared_ptr<const void>> filterKeepAlive;          // message thread frees these
    ps::StreamingImageFilter filterEngine;
    std::shared_ptr<const FilterSource> audioFilterSource;
    std::shared_ptr<const ps::FilterPicture> pendingFilterPicture;
    std::shared_ptr<const FilterSource> pendingFilterSource;
    bool hasPendingFilterPicture = false, hasPendingFilterSource = false;
    struct FilterTransport { bool valid = false, play = false; int fromSample = 0; } pendingFilterTransport;
    bool filterPlaying = false;
    double resampleFrac = 1.0; float rsL0 = 0, rsR0 = 0, rsL1 = 0, rsR1 = 0;
    std::atomic<bool> filterSounding { false };
    std::atomic<int> filterPosSamples { 0 };
    std::atomic<int> filterLength { 0 };

    std::atomic<bool> sounding { false };
    std::atomic<double> position { 0.0 };
    std::atomic<float> meter { 0.0f };

    std::atomic<float>* pMode = nullptr; std::atomic<float>* pLevel = nullptr; std::atomic<float>* pDeclick = nullptr;
    std::atomic<float>* pRelease = nullptr; std::atomic<float>* pTranspose = nullptr; std::atomic<float>* pRoot = nullptr;
    std::atomic<float>* pLoop = nullptr; std::atomic<float>* pOutput = nullptr; std::atomic<float>* pVoices = nullptr;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (PictosynthProcessor)
};
