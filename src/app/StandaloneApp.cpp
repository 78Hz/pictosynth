// Custom standalone application: JUCE's StandaloneFilterWindow (audio/MIDI device
// handling incl. ASIO, CoreAudio, WASAPI, DirectSound, ALSA, JACK) plus a few
// command-line options used for headless checks and batch rendering.
//
//   Pictosynth --demo                      load the demo picture
//   Pictosynth --open <file.pxs|image>     open a project or picture
//   Pictosynth --render <out.wav>          render (with --demo/--open) and quit, no window
//   Pictosynth --screenshot <out.png>      save a window snapshot after start-up and quit
//   Pictosynth --selftest <dir>            run the self test and quit
//   Pictosynth --export-state <file>       write plugin state (demo picture, MIDI mode) for host tests
//   Pictosynth --room filter [--filter-source <sound>] [--demo]   open in the Image Filter room
#include <JuceHeader.h>

#if JucePlugin_Build_Standalone && JUCE_USE_CUSTOM_PLUGIN_STANDALONE_APP

#include <juce_audio_plugin_client/Standalone/juce_StandaloneFilterWindow.h>
#include "PluginProcessor.h"
#include "PluginEditor.h"

int runSelfTest (const juce::File& dir);

class PictosynthStandaloneApp final : public juce::JUCEApplication
{
public:
    PictosynthStandaloneApp()
    {
        juce::PropertiesFile::Options options;
        options.applicationName = "Pictosynth";
        options.filenameSuffix = ".settings";
        options.osxLibrarySubFolder = "Application Support";
       #if JUCE_LINUX || JUCE_BSD
        options.folderName = "~/.config";
       #else
        options.folderName = "";
       #endif
        appProperties.setStorageParameters (options);
    }

    const juce::String getApplicationName() override    { return "Pictosynth"; }
    const juce::String getApplicationVersion() override { return JucePlugin_VersionString; }
    bool moreThanOneInstanceAllowed() override          { return true; }

    void initialise (const juce::String& commandLine) override
    {
        laf.setColourScheme (juce::LookAndFeel_V4::getDarkColourScheme());
        juce::LookAndFeel::setDefaultLookAndFeel (&laf);

        auto args = juce::StringArray::fromTokens (commandLine, true);
        for (auto& a : args) a = a.unquoted();
        auto argFile = [&] (const char* flag) -> juce::File
        {
            int i = args.indexOf (flag);
            return (i >= 0 && i + 1 < args.size()) ? juce::File::getCurrentWorkingDirectory().getChildFile (args[i + 1]) : juce::File();
        };

        if (auto dir = argFile ("--selftest"); dir != juce::File())
        {
            setApplicationReturnValue (runSelfTest (dir));
            quit();
            return;
        }

        if (auto out = argFile ("--export-state"); out != juce::File())
        {
            PictosynthProcessor proc;
            proc.doc.loadDemo();
            if (auto* m = proc.params.getParameter ("mode")) m->setValueNotifyingHost (m->convertTo0to1 (2.0f));
            if (auto* l = proc.params.getParameter ("loop")) l->setValueNotifyingHost (1.0f);
            juce::MemoryBlock mb;
            proc.getStateInformation (mb);
            bool ok = out.replaceWithData (mb.getData(), mb.getSize());
            setApplicationReturnValue (ok ? 0 : 1);
            quit();
            return;
        }

        if (auto out = argFile ("--render"); out != juce::File())
        {
            PictosynthProcessor proc;
            juce::String err;
            bool ok = true;
            if (auto in = argFile ("--open"); in.existsAsFile())
                ok = in.hasFileExtension ("pxs") ? proc.doc.loadProject (in, err) : proc.doc.importImage (in, err);
            else if (args.contains ("--demo"))
                proc.doc.loadDemo();
            if (ok)
            {
                auto t0 = juce::Time::getMillisecondCounterHiRes();
                ok = proc.doc.renderToFile (out, true, 1, err, 44100.0);
                std::printf ("render %s in %.0f ms\n", ok ? "ok" : "FAILED", juce::Time::getMillisecondCounterHiRes() - t0);
            }
            if (! ok) std::fprintf (stderr, "error: %s\n", err.toRawUTF8());
            setApplicationReturnValue (ok ? 0 : 1);
            quit();
            return;
        }

        mainWindow = std::make_unique<juce::StandaloneFilterWindow> (
            getApplicationName(),
            juce::LookAndFeel::getDefaultLookAndFeel().findColour (juce::ResizableWindow::backgroundColourId),
            createPluginHolder());
        mainWindow->setVisible (true);

        auto* editor = getEditor();
        if (editor)
        {
            const bool filterRoom = args.indexOf ("--room") >= 0 && args[args.indexOf ("--room") + 1] == "filter";
            auto& room = filterRoom ? editor->getFilterRoom() : editor->getMain();
            if (filterRoom) editor->showRoom (1);
            if (auto src = argFile ("--filter-source"); src.existsAsFile())
            {
                juce::String err;
                if (auto* proc = dynamic_cast<PictosynthProcessor*> (mainWindow->getAudioProcessor())) proc->loadFilterSource (src, err);
            }
            if (auto in = argFile ("--open"); in.existsAsFile()) room.openFile (in);
            else if (args.contains ("--demo")) room.loadDemo();
        }

        if (auto shot = argFile ("--screenshot"); shot != juce::File())
            juce::Timer::callAfterDelay (1500, [this, shot]
            {
                if (mainWindow)
                {
                    auto img = mainWindow->createComponentSnapshot (mainWindow->getLocalBounds());
                    shot.deleteFile();
                    juce::FileOutputStream os (shot);
                    juce::PNGImageFormat().writeImageToStream (img, os);
                }
                quit();
            });
    }

    void shutdown() override
    {
        mainWindow = nullptr;
        appProperties.saveIfNeeded();
        juce::LookAndFeel::setDefaultLookAndFeel (nullptr);
    }

    void systemRequestedQuit() override
    {
        if (mainWindow) mainWindow->pluginHolder->savePluginState();
        if (juce::ModalComponentManager::getInstance()->cancelAllModalComponents())
            juce::Timer::callAfterDelay (100, [] { if (auto* app = juce::JUCEApplicationBase::getInstance()) app->systemRequestedQuit(); });
        else
            quit();
    }

private:
    std::unique_ptr<juce::StandalonePluginHolder> createPluginHolder()
    {
        // Auto-open MIDI inputs so a keyboard works immediately in "MIDI notes" mode.
        return std::make_unique<juce::StandalonePluginHolder> (appProperties.getUserSettings(), false, juce::String{},
                                                               nullptr, juce::Array<juce::StandalonePluginHolder::PluginInOuts>{},
                                                               true);
    }

    PictosynthEditor* getEditor()
    {
        if (! mainWindow) return nullptr;
        if (auto* p = mainWindow->getAudioProcessor())
            return dynamic_cast<PictosynthEditor*> (p->getActiveEditor());
        return nullptr;
    }

    juce::LookAndFeel_V4 laf;
    juce::ApplicationProperties appProperties;
    std::unique_ptr<juce::StandaloneFilterWindow> mainWindow;
};

juce::JUCEApplicationBase* juce_CreateApplication() { return new PictosynthStandaloneApp(); }

#endif
