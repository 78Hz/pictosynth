#include "MainComponent.h"
#include "PluginProcessor.h"
#include "DisplacementPanel.h"
#if JucePlugin_Build_Standalone
 #include <juce_audio_plugin_client/Standalone/juce_StandaloneFilterWindow.h>
#endif

namespace
{
    struct ScaleDef { const char* name; std::vector<int> pcs; };
    const std::vector<ScaleDef>& scaleDefs()
    {
        static const std::vector<ScaleDef> s {
            { "Chromatic (snap to semitones)", { 0,1,2,3,4,5,6,7,8,9,10,11 } },
            { "Major", { 0,2,4,5,7,9,11 } },
            { "Natural Minor", { 0,2,3,5,7,8,10 } },
            { "Harmonic Minor", { 0,2,3,5,7,8,11 } },
            { "Melodic Minor", { 0,2,3,5,7,9,11 } },
            { "Major Pentatonic", { 0,2,4,7,9 } },
            { "Minor Pentatonic", { 0,3,5,7,10 } },
            { "Blues", { 0,3,5,6,7,10 } },
            { "Whole Tone", { 0,2,4,6,8,10 } },
            { "Dorian", { 0,2,3,5,7,9,10 } },
            { "Octaves and Fifths", { 0,7 } },
        };
        return s;
    }
    const char* keyNames[] = { "C","C#","D","D#","E","F","F#","G","G#","A","A#","B" };

    enum MenuIds
    {
        mNew = 1, mOpen, mSave, mSaveAs, mImportImage, mExportImage, mAnalyze, mAnalyzeGrid, mRender,
        mLoadScl, mSaveScl, mAudio, mDemo, mQuit,
        mUndo = 100, mRedo, mCut, mCopy, mPaste,
        mPasteMode = 110,      // + TransferMode
        mSelectAll = 130, mDeselect, mClear, mFill, mContrastUp, mContrastDown, mBrighter, mDarker,
        mProcess = 200,        // + Process
        mDisplace = 390,
        mFilterLoad = 395, mFilterApply, mFilterBatch, mFilterPass,
        mKey = 400, mFit = 420, mFilterScale = 450,
        mGridDefault = 500, mGridAddX, mGridOctaves, mGridEcho, mGridEchoOct, mGridClear, mGridFilter, mGridFilterInv,
        mLayerNew = 600, mLayerDup, mLayerMerge, mLayerDel, mLayerGrid, mLayerSelect = 610,
        mZoomIn = 700, mZoomOut, mZoomFit, mBeatLines, mOctaveLines,
        mShortcuts = 800, mAbout,
        mPresetAdd = 900, mPresetSave, mPresetDelete, mPresetNewLib, mPresetFactory, mPresetReveal, mPresetPrev, mPresetNext,
        mPresetLib = 950    // + library index
    };
}

MainComponent::MainComponent (PictosynthProcessor& p, Room whichRoom)
    : proc (p), room (whichRoom), doc (whichRoom == Room::Filter ? p.filterDoc : p.doc), canvasView (doc), tools (doc, canvasView),
      settings (doc, p.params, whichRoom == Room::Filter)
{
    setOpaque (true);
    addAndMakeVisible (menuBar);
#if JUCE_MAC
    menuBar.setVisible (false);
#endif
    viewport.setViewedComponent (&canvasView, false);
    viewport.setScrollBarsShown (true, true);
    addAndMakeVisible (viewport);
    toolsViewport.setViewedComponent (&tools, false);
    toolsViewport.setScrollBarsShown (true, false);
    addAndMakeVisible (toolsViewport);
    settingsViewport.setViewedComponent (&settings, false);
    settingsViewport.setScrollBarsShown (true, false);
    addAndMakeVisible (settingsViewport);

    for (juce::Component* c : std::initializer_list<juce::Component*> { &playBtn, &stopBtn, &loopBtn, &renderBtn, &analyzeBtn,
                                                                        &zoomIn, &zoomOut, &zoomFit, &volume, &statusLabel, &posLabel, &modeBox,
                                                                        &presetBox, &prevPreset, &nextPreset })
        addAndMakeVisible (c);
    playBtn.onClick = [this] { startPlay(); };
    stopBtn.onClick = [this] { stopPlay(); };
    renderBtn.onClick = [this] { renderToDisk(); };
    analyzeBtn.onClick = [this] { analyzeSound (false); };
    zoomIn.onClick = [this] { setZoom (canvasView.getZoomX() * 1.5f, canvasView.getZoomY() * 1.5f); };
    zoomOut.onClick = [this] { setZoom (canvasView.getZoomX() / 1.5f, canvasView.getZoomY() / 1.5f); };
    zoomFit.onClick = [this] { fitZoom(); };
    volume.setSliderStyle (juce::Slider::LinearHorizontal);
    volume.setTextBoxStyle (juce::Slider::NoTextBox, false, 0, 0);
    volume.setTooltip ("Output volume");
    modeBox.addItemList (proc.params.getParameter ("mode")->getAllValueStrings(), 1);
    modeBox.setTooltip ("Playback mode: Play button, follow the host timeline, or play the picture from MIDI notes");
    loopAttach = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment> (proc.params, "loop", loopBtn);
    volumeAttach = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (proc.params, "output", volume);
    modeAttach = std::make_unique<juce::AudioProcessorValueTreeState::ComboBoxAttachment> (proc.params, "mode", modeBox);
    statusLabel.setColour (juce::Label::textColourId, juce::Colours::lightgrey);
    statusLabel.setFont (juce::FontOptions (13.0f));
    posLabel.setColour (juce::Label::textColourId, juce::Colours::orange);
    posLabel.setJustificationType (juce::Justification::centredRight);

    canvasView.onHover = [this] (int x, int y, bool inside)
    {
        if (! inside) { setStatus ({}); return; }
        int row = doc.canvas.yToRow (y);
        double hz = doc.tuning.frequencyForRow (row);
        double cents = 0;
        auto note = ps::Tuning::noteName (hz, &cents);
        if (isFilter())
        {
            float l = 0, r = 0;
            if (auto* L = doc.activeLayerPtr()) { l = L->r.at (x, y); r = L->g.at (x, y); }
            auto dB = [] (float b) { float g = ps::FilterPicture::brightnessToGain (b); return g <= 0 ? juce::String ("-inf") : juce::String (20.0 * std::log10 (g), 1); };
            auto src = proc.getFilterSource();
            const double secs = src ? (x + 0.5) / doc.canvas.width() * src->length() / src->sampleRate : 0.0;
            juce::String s;
            s << "x " << x << "  row " << row << "   " << (hz >= 20000 ? juce::String ("--") : juce::String (note))
              << (cents >= 0 ? " +" : " ") << juce::String (cents, 1) << "c  " << juce::String (hz, 2) << " Hz"
              << "   t " << juce::String (secs, 3) << " s   gain L " << dB (l) << " dB  R " << dB (r) << " dB";
            setStatus (s);
            return;
        }
        double secs = x * doc.timeBase.spp / 44100.0;
        int ppb = std::max (1, doc.timeBase.pixelsPerBeat), bpm = std::max (1, doc.timeBase.beatsPerMeasure);
        int beat = x / ppb;
        float l = 0, r = 0;
        if (auto* L = doc.activeLayerPtr()) { l = L->r.at (x, y); r = L->g.at (x, y); }
        juce::String s;
        s << "x " << x << "  row " << row << "   " << (hz >= 20000 ? juce::String ("--") : juce::String (note))
          << (cents >= 0 ? " +" : " ") << juce::String (cents, 1) << "c  " << juce::String (hz, 2) << " Hz"
          << "   t " << juce::String (secs, 3) << " s  bar " << (beat / bpm + 1) << "." << (beat % bpm + 1)
          << "   L " << juce::String (l, 2) << "  R " << juce::String (r, 2);
        setStatus (s);
    };
    canvasView.onLiveEdit = [this] { scoreDirty = true; };
    canvasView.onSelectionChanged = [this]
    {
        auto s = doc.selection;
        if (isFilter()) return;
        proc.setPlayRange (s.isEmpty() ? 0 : s.x0, s.isEmpty() ? -1 : s.x1);
        if (! s.isEmpty())
            setStatus ("Selection " + juce::String (s.width()) + " x " + juce::String (s.height()) + " px, "
                       + juce::String (s.width() * doc.timeBase.spp / 44100.0, 3) + " s");
    };
    canvasView.onPickColour = [this] (float r, float g) { tools.setColourFromPick (r, g); };
    canvasView.onZoomRequest = [this] (float zx, float zy, juce::Point<int> a) { setZoom (zx, zy, a); };

    settings.onSoundSettingsChanged = [this] { soundSettingsChanged(); };
    settings.onPictureResized = [this] { fitZoom(); };
    settings.onLoadScl = [this] { loadScl(); };
    settings.onLayoutChanged = [safe = juce::Component::SafePointer<MainComponent> (this)]   // (MSVC: no `this` in nested captures)
    {
        juce::MessageManager::callAsync ([safe] { if (safe != nullptr) safe->resized(); });
    };

    doc.addChangeListener (this);
    setWantsKeyboardFocus (true);
    setSize (1440, 880);

    if (isFilter())
    {
        canvasView.showBeatLines = false;
        renderBtn.setButtonText ("Render filtered...");
        analyzeBtn.setButtonText ("Load sound...");
        analyzeBtn.onClick = [this] { loadFilterSource(); };
        renderBtn.onClick = [this] { renderFilter(); };
        for (juce::Component* c : std::initializer_list<juce::Component*> { &modeBox, &presetBox, &prevPreset, &nextPreset, &loopBtn })
            c->setVisible (false);
        settings.onLoadSource = [this] { loadFilterSource(); };
        settings.onRenderFilter = [this] { renderFilter(); };
        settings.onApplyFilter = [this] { applyFilter(); };
        settings.onBatchFilter = [this] { batchFilter(); };
        updateSourceInfo();
    }

    // presets: install the factory library on first use
    if (! isFilter() && ! presets.getRoot().getChildFile (PresetLibrary::factoryName).isDirectory())
        presets.installFactoryPresets (false);
    presets.setLibrary (PresetLibrary::factoryName);
    presetBox.setTextWhenNothingSelected ("Presets");
    presetBox.setTooltip ("Presets in the current library ([ and ] step through them)");
    presetBox.onChange = [this]
    {
        auto list = presets.getPresets();
        int i = presetBox.getSelectedId() - 1;
        if (i >= 0 && i < list.size() && list[i] != doc.file) loadPreset (list[i]);
    };
    prevPreset.onClick = [this] { stepPreset (-1); };
    nextPreset.onClick = [this] { stepPreset (1); };
    prevPreset.setTooltip ("Previous preset ([)");
    nextPreset.setTooltip ("Next preset (])");
    refreshPresetBox();

    startTimerHz (30);
    // The editor can be closed before this runs (hosts may open/close it instantly).
    juce::MessageManager::callAsync ([safe = juce::Component::SafePointer<MainComponent> (this)]
    {
        if (safe != nullptr) { safe->fitZoom(); if (safe->isShowing()) safe->grabKeyboardFocus(); }
    });
}

MainComponent::~MainComponent()
{
    doc.removeChangeListener (this);
    if (displaceWindow != nullptr) delete displaceWindow.getComponent();
}

// ---------------------------------------------------------------- layout ----
void MainComponent::paint (juce::Graphics& g)
{
    g.fillAll (juce::Colour (0xff17191c));
    // level meter
    g.setColour (juce::Colour (0xff0d0e10)); g.fillRect (meterArea);
    auto lvl = meterArea.withWidth (juce::roundToInt (meterArea.getWidth() * std::min (1.0f, meterValue)));
    g.setColour (meterValue > 0.95f ? juce::Colours::red : juce::Colours::limegreen);
    g.fillRect (lvl);
}

void MainComponent::resized()
{
    auto b = getLocalBounds();
#if ! JUCE_MAC
    menuBar.setBounds (b.removeFromTop (24));
#endif
    auto top = b.removeFromTop (36).reduced (6, 5);
    playBtn.setBounds (top.removeFromLeft (64)); top.removeFromLeft (4);
    stopBtn.setBounds (top.removeFromLeft (64)); top.removeFromLeft (4);
    loopBtn.setBounds (top.removeFromLeft (64)); top.removeFromLeft (12);
    renderBtn.setBounds (top.removeFromLeft (110)); top.removeFromLeft (4);
    analyzeBtn.setBounds (top.removeFromLeft (130)); top.removeFromLeft (12);
    zoomOut.setBounds (top.removeFromLeft (28)); top.removeFromLeft (2);
    zoomIn.setBounds (top.removeFromLeft (28)); top.removeFromLeft (2);
    zoomFit.setBounds (top.removeFromLeft (40)); top.removeFromLeft (12);
    modeBox.setBounds (top.removeFromLeft (170)); top.removeFromLeft (8);
    prevPreset.setBounds (top.removeFromLeft (24)); top.removeFromLeft (2);
    presetBox.setBounds (top.removeFromLeft (190)); top.removeFromLeft (2);
    nextPreset.setBounds (top.removeFromLeft (24)); top.removeFromLeft (8);
    meterArea = top.removeFromRight (120).reduced (0, 8);
    top.removeFromRight (6);
    volume.setBounds (top.removeFromRight (120));
    posLabel.setBounds (top.removeFromRight (220));

    statusLabel.setBounds (b.removeFromBottom (24).reduced (8, 0));
    auto left = b.removeFromLeft (230);
    auto right = b.removeFromRight (300);
    toolsViewport.setBounds (left);
    tools.setSize (left.getWidth() - (left.getHeight() < 620 ? toolsViewport.getScrollBarThickness() : 0), std::max (620, left.getHeight()));
    settingsViewport.setBounds (right);
    {
        const int sbw = settingsViewport.getScrollBarThickness();
        settings.setSize (right.getWidth() - sbw, 100);
        const int ideal = settings.getIdealHeight();
        settings.setSize (right.getWidth() - (ideal > right.getHeight() ? sbw : 0), std::max (ideal, right.getHeight()));
    }
    viewport.setBounds (b.reduced (2));
}

void MainComponent::setZoom (float zx, float zy, juce::Point<int> anchor)
{
    auto view = viewport.getViewPosition();
    float ox = canvasView.getZoomX(), oy = canvasView.getZoomY();
    canvasView.setZoom (zx, zy);
    if (anchor.x >= 0)
    {
        auto rel = anchor - view;
        juce::Point<int> np (juce::roundToInt (anchor.x * canvasView.getZoomX() / ox) - rel.x,
                             juce::roundToInt (anchor.y * canvasView.getZoomY() / oy) - rel.y);
        viewport.setViewPosition (np);
    }
}

void MainComponent::fitZoom()
{
    canvasView.pictureChanged();
    const int w = doc.canvas.width(), h = doc.canvas.height();
    juce::Rectangle<int> area (viewport.getWidth() - viewport.getScrollBarThickness(), viewport.getHeight() - viewport.getScrollBarThickness());
    float zx = std::max (0.125f, (float) (area.getWidth() - 4) / w);
    float zy = std::max (0.25f, (float) (area.getHeight() - 4) / h);
    setZoom (zx, zy);
}

void MainComponent::setStatus (const juce::String& s) { statusLabel.setText (s, juce::dontSendNotification); }

void MainComponent::updateTitle()
{
    juce::String t = "Pictosynth - " + (doc.file.existsAsFile() ? doc.file.getFileName() : juce::String ("Untitled"));
    if (onTitleChanged) onTitleChanged (t);
}

void MainComponent::showError (const juce::String& title, const juce::String& msg)
{
    juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::WarningIcon, title, msg);
}

// ------------------------------------------------------------- updates ----
void MainComponent::changeListenerCallback (juce::ChangeBroadcaster*)
{
    canvasView.pictureChanged();
    tools.refreshLayers();
    settings.refresh();
    tools.repaint();
    scoreDirty = true;
    updateTitle();
    if (! isFilter()) refreshPresetBox();
    menuItemsChanged();
}

void MainComponent::soundSettingsChanged()
{
    proc.updateSynthSettings();
    canvasView.repaint();
    scoreDirty = true;
}

void MainComponent::timerCallback()
{
    if (scoreDirty)
    {
        if (isFilter()) proc.updateFilterPicture(); else proc.updateScore();
        scoreDirty = false;
    }
    if (isFilter() && proc.getFilterSource().get() != shownSource) { updateSourceInfo(); menuItemsChanged(); }   // loaded elsewhere (session restore, command line)
    if (! isShowing()) return;
    const bool playing = isFilter() ? proc.isFilterPlaying() : proc.isPlaying();
    const double col = isFilter() ? proc.filterPositionColumns() : proc.positionColumns();
    canvasView.setPlayhead (col, playing);
    if (playing)
    {
        double secs = col * doc.timeBase.spp / 44100.0, total = doc.timeBase.secondsForWidth (doc.canvas.width());
        if (isFilter())
            if (auto src = proc.getFilterSource())
            {
                total = src->length() / src->sampleRate;
                secs = col / std::max (1, doc.canvas.width()) * total;
            }
        posLabel.setText (juce::String (secs, 2) + " s / " + juce::String (total, 2) + " s", juce::dontSendNotification);
        // follow the playhead
        auto vis = viewport.getViewArea();
        int px = juce::roundToInt (col * canvasView.getZoomX());
        if (px > vis.getRight() - 20 || px < vis.getX())
            viewport.setViewPosition (std::max (0, px - 40), vis.getY());
    }
    playBtn.setButtonText (playing ? "Restart" : "Play");
    float m = proc.meterLevel();
    if (std::abs (m - meterValue) > 0.005f) { meterValue = m; repaint (meterArea); }
}

// ------------------------------------------------------------ transport ----
void MainComponent::startPlay()
{
    if (isFilter())
    {
        if (! proc.getFilterSource()) { setStatus ("Load a sound to filter first (Load sound...)"); return; }
        proc.updateFilterPicture();
        scoreDirty = false;
        proc.playFilter (doc.selection.isEmpty() ? 0 : doc.selection.x0);
        return;
    }
    proc.updateScore();
    scoreDirty = false;
    proc.updateSynthSettings();
    auto s = doc.selection;
    int start = s.isEmpty() ? 0 : s.x0;
    proc.setPlayRange (start, s.isEmpty() ? -1 : s.x1);
    proc.play (start);
   #if JucePlugin_Build_Standalone
    if (proc.wrapperType == juce::AudioProcessor::wrapperType_Standalone)
        if (auto* h = juce::StandalonePluginHolder::getInstance())
            if (h->deviceManager.getCurrentAudioDevice() == nullptr)
                setStatus ("No audio output device - choose one in File > Audio/MIDI Settings. You can still Render to WAV.");
   #endif
}

void MainComponent::stopPlay()
{
    if (isFilter()) proc.stopFilter(); else proc.stop();
    canvasView.setPlayhead (0, false);
}
void MainComponent::togglePlay() { if (isFilter() ? proc.isFilterPlaying() : proc.isPlaying()) stopPlay(); else startPlay(); }

// ------------------------------------------------------------- keyboard ----
bool MainComponent::keyPressed (const juce::KeyPress& k)
{
    const auto mods = k.getModifiers();
    const bool cmd = mods.isCommandDown();
    const int code = k.getKeyCode();
    if (code == juce::KeyPress::spaceKey) { togglePlay(); return true; }
    if (! isFilter() && ! cmd && k.getTextCharacter() == '[') { stepPreset (-1); return true; }
    if (! isFilter() && ! cmd && k.getTextCharacter() == ']') { stepPreset (1); return true; }
    if (cmd && (code == 'Z' || code == 'z')) { mods.isShiftDown() ? doc.redo() : doc.undo(); return true; }
    if (cmd && (code == 'Y' || code == 'y')) { doc.redo(); return true; }
    if (cmd && (code == 'C' || code == 'c')) { doc.copySelection(); return true; }
    if (cmd && (code == 'X' || code == 'x')) { doc.cutSelection(); return true; }
    if (cmd && (code == 'V' || code == 'v')) { doc.paste (mods.isShiftDown() ? ps::TransferMode::Blend : canvasView.brush.transfer); return true; }
    if (cmd && (code == 'A' || code == 'a')) { doc.selection = { 0, 0, doc.canvas.width(), doc.canvas.height() }; canvasView.repaint(); return true; }
    if (cmd && (code == 'D' || code == 'd')) { doc.selection = {}; canvasView.repaint(); return true; }
    if (cmd && (code == 'S' || code == 's')) { saveProject (mods.isShiftDown()); return true; }
    if (cmd && (code == 'O' || code == 'o')) { openProject(); return true; }
    if (cmd && (code == 'N' || code == 'n')) { newPicture(); return true; }
    if (cmd && (code == 'R' || code == 'r')) { renderToDisk(); return true; }
    if (code == juce::KeyPress::deleteKey || code == juce::KeyPress::backspaceKey)
    {
        doc.pushUndo();
        if (auto* L = doc.activeLayerPtr()) ps::clearRect (*L, doc.targetRect());
        doc.changed();
        return true;
    }
    const int gx = std::max (1, doc.timeBase.pixelsPerBeat / 4);
    if (code == juce::KeyPress::leftKey)  { nudgeSelection (mods.isShiftDown() ? -gx : -1, 0); return true; }
    if (code == juce::KeyPress::rightKey) { nudgeSelection (mods.isShiftDown() ? gx : 1, 0); return true; }
    if (code == juce::KeyPress::upKey)    { nudgeSelection (0, -1); return true; }
    if (code == juce::KeyPress::downKey)  { nudgeSelection (0, 1); return true; }
    if (code == juce::KeyPress::pageUpKey)   { doc.applyProcess (mods.isShiftDown() ? ps::Process::FifthUp : ps::Process::OctaveUp); return true; }
    if (code == juce::KeyPress::pageDownKey) { doc.applyProcess (mods.isShiftDown() ? ps::Process::FifthDown : ps::Process::OctaveDown); return true; }
    if (! cmd)
    {
        switch (k.getTextCharacter())
        {
            case 'h': doc.applyProcess (ps::Process::Blur); return true;
            case 'r': doc.applyProcess (ps::Process::RepeatTwice); return true;
            case 't': doc.applyProcess (ps::Process::ReverseTime); return true;
            case '<': doc.applyProcess (ps::Process::TwiceFaster); return true;
            case '>': doc.applyProcess (ps::Process::TwiceSlower); return true;
            case 'j': doc.applyProcess (ps::Process::SwapRedGreen); return true;
            case '.': doc.applyProcess (ps::Process::AddFundamental); return true;
            case ',': doc.applyProcess (ps::Process::AddHarmonics); return true;
            case ';': doc.applyProcess (ps::Process::HarmonicMaximum); return true;
            case 'g': doc.pushUndo(); doc.drawDefaultGrid (true); doc.changed(); return true;
            case 'y': doc.echoToGrid (false); return true;
            case 'Y': doc.echoToGrid (true); return true;
            case 's': tools.selectBrush ((int) ps::BrushType::NumBrushes); return true;
            case 'p': tools.selectBrush ((int) ps::BrushType::Pen); return true;
            case 'e': tools.selectBrush ((int) ps::BrushType::Eraser); return true;
            default: break;
        }
    }
    return false;
}

void MainComponent::nudgeSelection (int dx, int dy)
{
    auto* L = doc.activeLayerPtr();
    if (! L || doc.selection.isEmpty()) return;
    auto s = doc.selection;
    doc.pushUndo();
    ps::Layer patch; patch.resize (s.width(), s.height());
    for (int y = 0; y < s.height(); ++y)
        for (int x = 0; x < s.width(); ++x)
        {
            patch.r.at (x, y) = L->r.at (s.x0 + x, s.y0 + y);
            patch.g.at (x, y) = L->g.at (s.x0 + x, s.y0 + y);
        }
    ps::clearRect (*L, s);
    ps::combine (*L, patch, s.x0 + dx, s.y0 + dy, ps::TransferMode::Maximum);
    doc.selection = ps::Rect { s.x0 + dx, s.y0 + dy, s.x1 + dx, s.y1 + dy }.clippedTo (doc.canvas.width(), doc.canvas.height());
    doc.changed();
}

// ----------------------------------------------------------------- menus ----
juce::StringArray MainComponent::getMenuBarNames()
{
    if (isFilter()) return { "File", "Edit", "Process", "Pitch", "Hot Filters", "Scale", "Grid", "Layer", "View", "Help" };
    return { "File", "Presets", "Edit", "Process", "Pitch", "Hot Filters", "Scale", "Grid", "Layer", "View", "Help" };
}

juce::PopupMenu MainComponent::getMenuForIndex (int index, const juce::String& menuName)
{
    if (menuName == "Presets") return presetsMenu();
    if (! isFilter() && index > 1) --index;   // indices below follow the menus without "Presets"
    juce::PopupMenu m;
    auto add = [&m] (int id, const juce::String& text, const juce::String& key = {}, bool enabled = true, bool ticked = false)
    {
        juce::PopupMenu::Item it (text);
        it.itemID = id; it.isEnabled = enabled; it.isTicked = ticked;
        if (key.isNotEmpty()) it.shortcutKeyDescription = key;
        m.addItem (it);
    };
    const juce::String cmd = juce::SystemStats::getOperatingSystemType() & juce::SystemStats::MacOSX ? "Cmd+" : "Ctrl+";

    switch (index)
    {
        case 0:
            add (mNew, "New Picture...", cmd + "N");
            add (mOpen, "Open Project...", cmd + "O");
            add (mSave, "Save Project", cmd + "S");
            add (mSaveAs, "Save Project As...", cmd + "Shift+S");
            m.addSeparator();
            add (mImportImage, "Import Picture File (PNG/JPG/GIF)...");
            add (mExportImage, "Export Picture as PNG...");
            m.addSeparator();
            if (isFilter())
            {
                add (mFilterLoad, "Load Sound to Filter...");
                add (mRender, "Render Filtered Sound...", cmd + "R", proc.getFilterSource() != nullptr);
                add (mFilterApply, "Apply Filter to Sound", {}, proc.getFilterSource() != nullptr);
                add (mFilterBatch, "Process Sounds Folder...");
                add (mFilterPass, "New Pass-Through Filter (50% grey)");
                m.addSeparator();
            }
            add (mAnalyze, "Analyze Sound File to Picture...");
            add (mAnalyzeGrid, "Analyze Sound File to Grid Layer...");
            if (! isFilter()) add (mRender, "Render to Disk (WAV/AIFF)...", cmd + "R");
            m.addSeparator();
            add (mLoadScl, "Load Custom Tuning (.scl)...");
            add (mSaveScl, "Export Current Tuning (.scl)...");
            m.addSeparator();
            add (mDemo, isFilter() ? "Load Demo Filter (sweeping band)" : "Load Demo Picture");
            if (proc.wrapperType == juce::AudioProcessor::wrapperType_Standalone)
                add (mAudio, "Audio/MIDI Settings (ASIO, CoreAudio, WASAPI, ALSA, JACK)...");
#if ! JUCE_MAC
            if (proc.wrapperType == juce::AudioProcessor::wrapperType_Standalone)
            {
                m.addSeparator();
                add (mQuit, "Quit");
            }
#endif
            break;
        case 1:
        {
            add (mUndo, "Undo", cmd + "Z", doc.canUndo());
            add (mRedo, "Redo", cmd + "Shift+Z", doc.canRedo());
            m.addSeparator();
            add (mCut, "Cut", cmd + "X");
            add (mCopy, "Copy", cmd + "C");
            add (mPaste, "Paste (brush transfer mode)", cmd + "V", doc.hasClipboard());
            juce::PopupMenu pm;
            for (int i = 0; i < (int) ps::TransferMode::NumModes; ++i)
                pm.addItem (mPasteMode + i, juce::String ("Paste: ") + ps::transferModeName ((ps::TransferMode) i), doc.hasClipboard());
            m.addSubMenu ("Paste & Combine", pm);
            m.addSeparator();
            add (mSelectAll, "Select All", cmd + "A");
            add (mDeselect, "Deselect", cmd + "D");
            add (mClear, "Clear", "Del");
            add (mFill, "Fill with Brush Colour");
            m.addSeparator();
            add (mContrastUp, "Contrast +");
            add (mContrastDown, "Contrast -");
            add (mBrighter, "Luminance +");
            add (mDarker, "Luminance -");
            break;
        }
        case 2: case 3: case 4:
        {
            const char* want = index == 2 ? "Process" : index == 3 ? "Pitch" : "Hot Filters";
            for (int i = 0; i < (int) ps::Process::NumProcesses; ++i)
                if (juce::String (ps::processMenu ((ps::Process) i)) == want)
                    add (mProcess + i, ps::processName ((ps::Process) i));
            if (index == 2)
            {
                m.addSeparator();
                add (mDisplace, "Displacement Map...");
            }
            if (index == 4)
            {
                m.addSeparator();
                m.addItem (-1, "Interval = 1/4 beat (" + juce::String (std::max (1, doc.timeBase.pixelsPerBeat / 4)) + " px)", false);
            }
            break;
        }
        case 5:
        {
            juce::PopupMenu keys;
            for (int k = 0; k < 12; ++k) keys.addItem (mKey + k, keyNames[k], true, k == fitKey);
            m.addSubMenu ("Key: " + juce::String (keyNames[fitKey]), keys);
            m.addSeparator();
            for (int i = 0; i < (int) scaleDefs().size(); ++i)
                add (mFit + i, juce::String ("Fit to ") + scaleDefs()[(size_t) i].name);
            m.addSeparator();
            for (int i = 0; i < (int) scaleDefs().size(); ++i)
                add (mFilterScale + i, juce::String ("Filter to ") + scaleDefs()[(size_t) i].name);
            break;
        }
        case 6:
            add (mGridDefault, "Draw Default Grid", "g");
            add (mGridAddX, "Add Beat Lines");
            add (mGridOctaves, "Draw Octaves Grid");
            add (mGridEcho, "Echo Current Layer to Grid", "y");
            add (mGridEchoOct, "Echo Current Layer (all octaves)", "Y");
            add (mGridClear, "Clear Grid");
            m.addSeparator();
            add (mGridFilter, "Filter Layer with Grid");
            add (mGridFilterInv, "Filter Layer with Inverse Grid");
            break;
        case 7:
            add (mLayerNew, "New Layer");
            add (mLayerDup, "Duplicate Layer", {}, doc.canvas.activeLayer >= 0);
            add (mLayerMerge, "Merge Down", {}, doc.canvas.activeLayer > 0);
            add (mLayerDel, "Delete Layer", {}, doc.canvas.activeLayer >= 0 && doc.canvas.layers.size() > 1);
            m.addSeparator();
            add (mLayerGrid, "Grid Layer", {}, true, doc.canvas.activeLayer < 0);
            for (int i = 0; i < (int) doc.canvas.layers.size() && i < 64; ++i)
                add (mLayerSelect + i, juce::String (doc.canvas.layers[(size_t) i].name), {}, true, doc.canvas.activeLayer == i);
            break;
        case 8:
            add (mZoomIn, "Zoom In");
            add (mZoomOut, "Zoom Out");
            add (mZoomFit, "Fit Picture to Window");
            m.addSeparator();
            add (mBeatLines, "Show Beat Lines", {}, true, canvasView.showBeatLines);
            add (mOctaveLines, "Show Octave Lines", {}, true, canvasView.showOctaveLines);
            break;
        case 9:
            add (mShortcuts, "Keyboard Shortcuts");
            add (mAbout, "About Pictosynth");
            break;
        default: break;
    }
    return m;
}

void MainComponent::menuItemSelected (int id, int)
{
    if (id >= mProcess && id < mProcess + (int) ps::Process::NumProcesses) { doc.applyProcess ((ps::Process) (id - mProcess)); return; }
    if (id >= mPasteMode && id < mPasteMode + (int) ps::TransferMode::NumModes) { doc.paste ((ps::TransferMode) (id - mPasteMode)); return; }
    if (id >= mKey && id < mKey + 12) { fitKey = id - mKey; menuItemsChanged(); return; }
    const int nScales = (int) scaleDefs().size();
    if ((id >= mFit && id < mFit + nScales) || (id >= mFilterScale && id < mFilterScale + nScales))
    {
        bool fit = id < mFilterScale;
        auto& def = scaleDefs()[(size_t) (id - (fit ? mFit : mFilterScale))];
        if (auto* L = doc.activeLayerPtr())
        {
            doc.pushUndo();
            ps::fitToScale (*L, doc.targetRect(), doc.tuning, def.pcs, fitKey, fit);
            doc.changed();
        }
        return;
    }
    if (id >= mLayerSelect && id < mLayerSelect + 64) { doc.canvas.activeLayer = id - mLayerSelect; doc.changed(); return; }
    if (id >= mPresetLib && id < mPresetLib + 50)
    {
        auto libs = presets.getLibraries();
        presets.setLibrary (libs[id - mPresetLib]);
        refreshPresetBox();
        if (auto first = presets.getPresets(); ! first.isEmpty()) loadPreset (first.getFirst());
        return;
    }

    auto contrast = [this] (float c, float l)
    {
        if (auto* L = doc.activeLayerPtr()) { doc.pushUndo(); ps::contrastLuminance (*L, doc.targetRect(), c, l); doc.changed(); }
    };

    switch (id)
    {
        case mDisplace:
        {
            if (displaceWindow != nullptr) { displaceWindow->toFront (true); break; }
            juce::DialogWindow::LaunchOptions o;
            o.content.setOwned (new DisplacementPanel (doc));
            o.dialogTitle = "Displacement Map";
            o.dialogBackgroundColour = juce::Colour (0xff202328);
            o.useNativeTitleBar = true;
            o.resizable = false;
            o.componentToCentreAround = this;
            displaceWindow = o.launchAsync();
            break;
        }
        case mFilterLoad: loadFilterSource(); break;
        case mFilterApply: applyFilter(); break;
        case mFilterBatch: batchFilter(); break;
        case mFilterPass:
            stopPlay();
            doc.pushUndo();
            doc.makePassThroughFilter (doc.canvas.width(), doc.canvas.height());
            doc.changed();
            fitZoom();
            break;
        case mPresetAdd: addPreset(); break;
        case mPresetSave:
        {
            juce::String err;
            proc.syncDocFromParams();
            if (! presets.savePreset (doc, doc.file, err)) showError ("Save preset failed", err);
            else setStatus ("Saved preset " + doc.file.getFileNameWithoutExtension());
            break;
        }
        case mPresetDelete: deletePreset(); break;
        case mPresetPrev: stepPreset (-1); break;
        case mPresetNext: stepPreset (1); break;
        case mPresetFactory:
        {
            int n = presets.installFactoryPresets (true);
            presets.setLibrary (PresetLibrary::factoryName);
            refreshPresetBox();
            setStatus ("Reinstalled " + juce::String (n) + " factory presets");
            break;
        }
        case mPresetReveal: presets.libraryFolder().revealToUser(); break;
        case mPresetNewLib:
        {
            auto* aw = new juce::AlertWindow ("New preset library", "Name of the new library (a folder of presets)", juce::MessageBoxIconType::NoIcon);
            aw->addTextEditor ("name", "My Presets");
            aw->addButton ("Create", 1, juce::KeyPress (juce::KeyPress::returnKey));
            aw->addButton ("Cancel", 0, juce::KeyPress (juce::KeyPress::escapeKey));
            aw->enterModalState (true, juce::ModalCallbackFunction::create ([safe = juce::Component::SafePointer<MainComponent> (this), aw] (int r)
            {
                if (r != 1 || safe == nullptr) return;
                safe->presets.setLibrary (aw->getTextEditorContents ("name"));
                safe->refreshPresetBox();
                safe->setStatus ("Library '" + safe->presets.getLibrary() + "' - use Presets > Add Preset to fill it");
            }), true);
            break;
        }
        case mNew: newPicture(); break;
        case mOpen: openProject(); break;
        case mSave: saveProject (false); break;
        case mSaveAs: saveProject (true); break;
        case mImportImage: importImage(); break;
        case mExportImage: exportImage(); break;
        case mAnalyze: analyzeSound (false); break;
        case mAnalyzeGrid: analyzeSound (true); break;
        case mRender: renderToDisk(); break;
        case mLoadScl: loadScl(); break;
        case mSaveScl: saveScl(); break;
        case mAudio: showAudioSettings(); break;
        case mDemo: loadDemo(); break;
        case mQuit: juce::JUCEApplication::getInstance()->systemRequestedQuit(); break;
        case mUndo: doc.undo(); break;
        case mRedo: doc.redo(); break;
        case mCut: doc.cutSelection(); break;
        case mCopy: doc.copySelection(); break;
        case mPaste: doc.paste (canvasView.brush.transfer); break;
        case mSelectAll: doc.selection = { 0, 0, doc.canvas.width(), doc.canvas.height() }; canvasView.repaint(); break;
        case mDeselect: doc.selection = {}; canvasView.repaint(); break;
        case mClear: if (auto* L = doc.activeLayerPtr()) { doc.pushUndo(); ps::clearRect (*L, doc.targetRect()); doc.changed(); } break;
        case mFill:
            if (auto* L = doc.activeLayerPtr())
            {
                auto& b = canvasView.brush;
                doc.pushUndo();
                ps::fill (*L, doc.targetRect(), b.red * b.intensity, doc.canvas.isStereo() ? b.green * b.intensity : b.red * b.intensity);
                doc.changed();
            }
            break;
        case mContrastUp: contrast (1.25f, 0.0f); break;
        case mContrastDown: contrast (0.8f, 0.0f); break;
        case mBrighter: contrast (1.0f, 0.08f); break;
        case mDarker: contrast (1.0f, -0.08f); break;
        case mGridDefault: doc.pushUndo(); doc.drawDefaultGrid (true); doc.changed(); break;
        case mGridAddX:
        {
            doc.pushUndo();
            const int ppb = std::max (1, doc.timeBase.pixelsPerBeat), ppm = ppb * std::max (1, doc.timeBase.beatsPerMeasure);
            for (int x = 0; x < doc.canvas.width(); x += ppb)
                for (int y = 0; y < doc.canvas.height(); ++y)
                    doc.canvas.grid.at (x, y) = std::max (doc.canvas.grid.at (x, y), x % ppm == 0 ? 0.45f : 0.2f);
            doc.changed();
            break;
        }
        case mGridOctaves: doc.drawOctavesGrid(); break;
        case mGridEcho: doc.echoToGrid (false); break;
        case mGridEchoOct: doc.echoToGrid (true); break;
        case mGridClear: doc.pushUndo(); doc.canvas.grid.clear(); doc.changed(); break;
        case mGridFilter: case mGridFilterInv:
            if (auto* L = doc.activeLayerPtr()) { doc.pushUndo(); ps::filterWithPlane (*L, doc.targetRect(), doc.canvas.grid, id == mGridFilterInv); doc.changed(); }
            break;
        case mLayerNew: doc.pushUndo(); doc.canvas.addLayer ("Layer " + std::to_string (doc.canvas.layers.size() + 1)); doc.changed(); break;
        case mLayerDup: if (doc.canvas.activeLayer >= 0) { doc.pushUndo(); doc.canvas.duplicateLayer (doc.canvas.activeLayer); doc.changed(); } break;
        case mLayerMerge: if (doc.canvas.activeLayer > 0) { doc.pushUndo(); doc.canvas.mergeDown (doc.canvas.activeLayer); doc.changed(); } break;
        case mLayerDel: if (doc.canvas.activeLayer >= 0) { doc.pushUndo(); doc.canvas.deleteLayer (doc.canvas.activeLayer); doc.changed(); } break;
        case mLayerGrid: doc.canvas.activeLayer = -1; doc.changed(); break;
        case mZoomIn: setZoom (canvasView.getZoomX() * 1.5f, canvasView.getZoomY() * 1.5f); break;
        case mZoomOut: setZoom (canvasView.getZoomX() / 1.5f, canvasView.getZoomY() / 1.5f); break;
        case mZoomFit: fitZoom(); break;
        case mBeatLines: canvasView.showBeatLines = ! canvasView.showBeatLines; canvasView.repaint(); menuItemsChanged(); break;
        case mOctaveLines: canvasView.showOctaveLines = ! canvasView.showOctaveLines; canvasView.repaint(); menuItemsChanged(); break;
        case mShortcuts:
            juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::InfoIcon, "Keyboard Shortcuts",
                "Space  play / stop (plays the selection if there is one)\n"
                "[ ]  previous / next preset\n"
                "Alt-click  eyedropper (pick brush brightness and pan)\n"
                "Shift-drag  constrain stroke to one pitch row\n"
                "Cmd/Ctrl-drag  snap to the tool grid\n"
                "Right-drag  select rectangle (any tool)\n"
                "Arrows  nudge selection 1 px (Shift: 1/4 beat)\n"
                "Page Up/Down  transpose octave (Shift: fifth)\n"
                "Cmd/Ctrl + wheel  zoom (Shift: vertical only, Alt: horizontal only)\n\n"
                "h blur   r repeat twice   t reverse time   < twice faster   > twice slower\n"
                "j swap red/green   . add fundamental   , add harmonics   ; harmonic maximum\n"
                "g default grid   y echo to grid   Y echo all octaves\n"
                "p pen   e eraser   s select tool\n"
                "Cmd/Ctrl: N new  O open  S save  R render  Z undo  Shift-Z redo  C/X/V  A select all  D deselect");
            break;
        case mAbout:
            juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::InfoIcon, "About Pictosynth",
                "Pictosynth 0.1 - an image-to-sound synthesizer.\n"
                "Paint sound: x = time, y = pitch (tuning space), brightness = amplitude, red/green = left/right.\n"
                "Inspired by the Image Synth concept; an independent implementation.\n"
                "Built with JUCE.");
            break;
        default: break;
    }
}

// --------------------------------------------------------- file actions ----
void MainComponent::newPicture()
{
    auto* aw = new juce::AlertWindow ("New Picture", "Picture size (width = time, height = pitch rows)", juce::MessageBoxIconType::NoIcon);
    aw->addTextEditor ("w", juce::String (doc.canvas.width()), "Width (px)");
    aw->addTextEditor ("h", juce::String (doc.canvas.height()), "Height (px)");
    aw->addComboBox ("st", { "Stereo (red/green)", "Mono (grey)" }, "Channels");
    aw->getComboBoxComponent ("st")->setSelectedItemIndex (doc.canvas.isStereo() ? 0 : 1);
    aw->addButton ("Create", 1, juce::KeyPress (juce::KeyPress::returnKey));
    aw->addButton ("Cancel", 0, juce::KeyPress (juce::KeyPress::escapeKey));
    aw->enterModalState (true, juce::ModalCallbackFunction::create ([safe = juce::Component::SafePointer<MainComponent> (this), aw] (int r)
    {
        auto* self = safe.getComponent();
        if (self == nullptr) return;
        auto& document = self->doc;
        if (r == 1)
        {
            int w = juce::jlimit (1, 32768, aw->getTextEditorContents ("w").getIntValue());
            int h = juce::jlimit (1, 4096, aw->getTextEditorContents ("h").getIntValue());
            bool stereo = aw->getComboBoxComponent ("st")->getSelectedItemIndex() == 0;
            self->stopPlay();
            document.pushUndo();
            document.canvas = ps::Canvas (w, h, stereo);
            document.selection = {};
            document.file = juce::File();
            document.changed();
            self->fitZoom();
        }
    }), true);
}

void MainComponent::openProject()
{
    chooser = std::make_unique<juce::FileChooser> ("Open project or picture", juce::File(), "*.pxs;*.png;*.jpg;*.jpeg;*.gif");
    chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                          [this] (const juce::FileChooser& fc) { auto f = fc.getResult(); if (f.existsAsFile()) openFile (f); });
}

bool MainComponent::openFile (const juce::File& f)
{
    juce::String err;
    bool ok = f.hasFileExtension ("pxs") ? doc.loadProject (f, err) : doc.importImage (f, err);
    if (! ok) { showError ("Could not open file", err); return false; }
    if (f.hasFileExtension ("pxs")) proc.syncParamsFromDoc();
    fitZoom();
    return true;
}

void MainComponent::saveProject (bool saveAs)
{
    if (! saveAs && doc.file.existsAsFile())
    {
        juce::String err;
        proc.syncDocFromParams();
        if (! doc.saveProject (doc.file, err)) showError ("Save failed", err);
        else setStatus ("Saved " + doc.file.getFullPathName());
        return;
    }
    chooser = std::make_unique<juce::FileChooser> ("Save project", doc.file.existsAsFile() ? doc.file : juce::File::getSpecialLocation (juce::File::userDocumentsDirectory).getChildFile ("Untitled.pxs"), "*.pxs");
    chooser->launchAsync (juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::warnAboutOverwriting,
                          [this] (const juce::FileChooser& fc)
    {
        auto f = fc.getResult();
        if (f == juce::File()) return;
        f = f.withFileExtension ("pxs");
        juce::String err;
        proc.syncDocFromParams();
        if (! doc.saveProject (f, err)) showError ("Save failed", err);
        else { setStatus ("Saved " + f.getFullPathName()); updateTitle(); }
    });
}

void MainComponent::importImage()
{
    chooser = std::make_unique<juce::FileChooser> ("Import picture (scaled to the current size)", juce::File(), "*.png;*.jpg;*.jpeg;*.gif");
    chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                          [this] (const juce::FileChooser& fc)
    {
        auto f = fc.getResult();
        if (! f.existsAsFile()) return;
        juce::String err;
        if (! doc.importImage (f, err)) showError ("Import failed", err);
    });
}

void MainComponent::exportImage()
{
    chooser = std::make_unique<juce::FileChooser> ("Export picture as PNG", juce::File::getSpecialLocation (juce::File::userDocumentsDirectory).getChildFile ("picture.png"), "*.png");
    chooser->launchAsync (juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::warnAboutOverwriting,
                          [this] (const juce::FileChooser& fc)
    {
        auto f = fc.getResult();
        if (f == juce::File()) return;
        juce::String err;
        if (! doc.exportImage (f.withFileExtension ("png"), err)) showError ("Export failed", err);
    });
}

void MainComponent::analyzeSound (bool toGrid)
{
    chooser = std::make_unique<juce::FileChooser> ("Analyze sound file", juce::File(), doc.formats.getWildcardForAllFormats());
    chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                          [this, toGrid] (const juce::FileChooser& fc)
    {
        auto f = fc.getResult();
        if (! f.existsAsFile()) return;
        stopPlay();
        juce::String err;
        juce::MouseCursor::showWaitCursor();
        bool ok = doc.analyzeSoundFile (f, toGrid, err);
        juce::MouseCursor::hideWaitCursor();
        if (! ok) showError ("Analysis failed", err);
        else setStatus ("Analyzed " + f.getFileName() + (toGrid ? " into the grid layer" : " - picture duration set to match the sound"));
    });
}

void MainComponent::renderToDisk()
{
    if (isFilter()) { renderFilter(); return; }
    chooser = std::make_unique<juce::FileChooser> ("Render to disk", juce::File::getSpecialLocation (juce::File::userDocumentsDirectory).getChildFile ("render.wav"), "*.wav;*.aif;*.aiff");
    chooser->launchAsync (juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::warnAboutOverwriting,
                          [this] (const juce::FileChooser& fc)
    {
        auto f = fc.getResult();
        if (f == juce::File()) return;
        if (! f.hasFileExtension ("wav;aif;aiff")) f = f.withFileExtension ("wav");
        juce::String err;
        juce::MouseCursor::showWaitCursor();
        double sr = proc.getSampleRate() > 0 ? proc.getSampleRate() : 44100.0;
        proc.syncDocFromParams();
        bool ok = doc.renderToFile (f, true, loopBtn.getToggleState() ? 2 : 1, err, sr);
        juce::MouseCursor::hideWaitCursor();
        if (! ok) showError ("Render failed", err);
        else setStatus ("Rendered " + f.getFullPathName() + " (" + juce::String (sr, 0) + " Hz, 24-bit, normalised)");
    });
}

void MainComponent::loadScl()
{
    chooser = std::make_unique<juce::FileChooser> ("Load Scala tuning", juce::File(), "*.scl");
    chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                          [this] (const juce::FileChooser& fc)
    {
        auto f = fc.getResult();
        if (! f.existsAsFile()) { settings.refresh(); return; }
        juce::String err;
        if (! doc.loadScl (f, err)) showError ("Could not read tuning", err);
        else { soundSettingsChanged(); setStatus ("Custom tuning: " + juce::String (doc.tuning.getScale().name)); }
        settings.refresh();
    });
}

void MainComponent::saveScl()
{
    chooser = std::make_unique<juce::FileChooser> ("Export tuning", juce::File::getSpecialLocation (juce::File::userDocumentsDirectory).getChildFile ("tuning.scl"), "*.scl");
    chooser->launchAsync (juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::warnAboutOverwriting,
                          [this] (const juce::FileChooser& fc)
    {
        auto f = fc.getResult();
        if (f == juce::File()) return;
        juce::String err;
        if (! doc.saveScl (f.withFileExtension ("scl"), err)) showError ("Export failed", err);
    });
}

void MainComponent::showAudioSettings()
{
   #if JucePlugin_Build_Standalone
    if (auto* h = juce::StandalonePluginHolder::getInstance())
        h->showAudioSettingsDialog();
   #endif
}

// ------------------------------------------------------------------ demo ----
void MainComponent::loadDemo()
{
    if (isFilter())
    {
        stopPlay();
        doc.loadDemoFilter();
        fitZoom();
        setStatus (proc.getFilterSource() ? "Demo filter loaded - press Space to hear it" : "Demo filter loaded - load a sound, then press Space");
        return;
    }
    stopPlay();
    doc.loadDemo();
    proc.syncParamsFromDoc();
    fitZoom();
    setStatus ("Demo picture loaded - press Space or Play");
}

// ---------------------------------------------------------------- presets ----
juce::PopupMenu MainComponent::presetsMenu()
{
    juce::PopupMenu m;
    const bool inLibrary = doc.file.existsAsFile() && doc.file.isAChildOf (presets.libraryFolder());
    m.addItem (mPresetPrev, "Previous Preset  [");
    m.addItem (mPresetNext, "Next Preset  ]");
    m.addSeparator();
    m.addItem (mPresetAdd, "Add Preset...");
    m.addItem (mPresetSave, "Save Current Preset", inLibrary);
    m.addItem (mPresetDelete, "Delete Current Preset...", inLibrary);
    m.addSeparator();
    juce::PopupMenu libs;
    auto names = presets.getLibraries();
    for (int i = 0; i < names.size() && i < 50; ++i)
        libs.addItem (mPresetLib + i, names[i], true, names[i] == presets.getLibrary());
    libs.addSeparator();
    libs.addItem (mPresetNewLib, "New Library...");
    m.addSubMenu ("Library: " + presets.getLibrary(), libs);
    m.addItem (mPresetFactory, "Reinstall Factory Presets");
    m.addItem (mPresetReveal, "Show Presets Folder");
    return m;
}

void MainComponent::refreshPresetBox()
{
    auto list = presets.getPresets();
    presetBox.clear (juce::dontSendNotification);
    for (int i = 0; i < list.size(); ++i)
        presetBox.addItem (list[i].getFileNameWithoutExtension(), i + 1);
    int cur = list.indexOf (doc.file);
    if (cur >= 0) presetBox.setSelectedId (cur + 1, juce::dontSendNotification);
    else presetBox.setText (presets.getLibrary(), juce::dontSendNotification);
}

void MainComponent::loadPreset (const juce::File& f)
{
    if (! f.existsAsFile()) return;
    const bool wasPlaying = proc.isPlaying();
    juce::String err;
    if (! doc.loadProject (f, err)) { showError ("Could not load preset", err); return; }
    proc.syncParamsFromDoc();
    fitZoom();
    refreshPresetBox();
    setStatus ("Preset: " + f.getFileNameWithoutExtension());
    if (wasPlaying) startPlay();
}

void MainComponent::stepPreset (int delta)
{
    auto f = presets.neighbour (doc.file, delta);
    if (f.existsAsFile()) loadPreset (f);
}

void MainComponent::addPreset()
{
    auto* aw = new juce::AlertWindow ("Add Preset", "Save the current sound picture into library '" + presets.getLibrary() + "'",
                                      juce::MessageBoxIconType::NoIcon);
    aw->addTextEditor ("name", doc.file.existsAsFile() ? doc.file.getFileNameWithoutExtension() + " 2" : juce::String ("My Preset"));
    aw->addButton ("Add", 1, juce::KeyPress (juce::KeyPress::returnKey));
    aw->addButton ("Cancel", 0, juce::KeyPress (juce::KeyPress::escapeKey));
    aw->enterModalState (true, juce::ModalCallbackFunction::create ([safe = juce::Component::SafePointer<MainComponent> (this), aw] (int r)
    {
        if (r != 1 || safe == nullptr) return;
        juce::String err;
        safe->proc.syncDocFromParams();
        auto f = safe->presets.addPreset (safe->doc, aw->getTextEditorContents ("name"), err);
        if (f == juce::File()) { safe->showError ("Add preset failed", err); return; }
        safe->refreshPresetBox();
        safe->updateTitle();
        safe->setStatus ("Added preset " + f.getFileNameWithoutExtension());
    }), true);
}

void MainComponent::deletePreset()
{
    auto f = doc.file;
    if (! f.isAChildOf (presets.libraryFolder())) return;
    auto opts = juce::MessageBoxOptions{}.withIconType (juce::MessageBoxIconType::WarningIcon)
                                         .withTitle ("Delete preset")
                                         .withMessage ("Delete '" + f.getFileNameWithoutExtension() + "'? This cannot be undone.")
                                         .withButton ("Delete", 1)
                                         .withButton ("Cancel", 0)
                                         .withAssociatedComponent (this);
    messageBox = juce::AlertWindow::showScopedAsync (opts, [safe = juce::Component::SafePointer<MainComponent> (this), f] (int r)
    {
        if (r != 1 || safe == nullptr) return;
        auto next = safe->presets.neighbour (f, 1);
        safe->presets.deletePreset (f);
        safe->doc.file = juce::File();
        if (next != f && next.existsAsFile()) safe->loadPreset (next);
        safe->refreshPresetBox();
    });
}

// ----------------------------------------------------------- Image Filter ----
void MainComponent::updateSourceInfo()
{
    auto src = proc.getFilterSource();
    shownSource = src.get();
    if (! src) { settings.setSourceInfo ("No sound loaded - Load sound... (WAV, AIFF, FLAC, OGG; up to 10 min)"); return; }
    settings.setSourceInfo (src->file.getFileName() + "\n" + juce::String (src->length() / src->sampleRate, 2) + " s, "
                            + juce::String (src->sampleRate / 1000.0, 1) + " kHz, " + (src->right.empty() ? "mono" : "stereo"));
}

void MainComponent::loadFilterSource()
{
    chooser = std::make_unique<juce::FileChooser> ("Sound to filter", juce::File(), doc.formats.getWildcardForAllFormats());
    chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles, [this] (const juce::FileChooser& fc)
    {
        auto f = fc.getResult();
        if (! f.existsAsFile()) return;
        juce::String err;
        juce::MouseCursor::showWaitCursor();
        bool ok = proc.loadFilterSource (f, err);
        juce::MouseCursor::hideWaitCursor();
        if (! ok) { showError ("Could not load the sound", err); return; }
        updateSourceInfo();
        menuItemsChanged();
        setStatus ("Loaded " + f.getFileName() + " - press Space to hear it through the picture");
    });
}

void MainComponent::renderFilter()
{
    auto src = proc.getFilterSource();
    if (! src) { setStatus ("Load a sound to filter first"); return; }
    auto suggested = src->file.getSiblingFile (src->file.getFileNameWithoutExtension() + " filtered.wav");
    chooser = std::make_unique<juce::FileChooser> ("Render filtered sound", suggested, "*.wav");
    chooser->launchAsync (juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::warnAboutOverwriting, [this] (const juce::FileChooser& fc)
    {
        auto f = fc.getResult();
        if (f == juce::File()) return;
        juce::String err;
        juce::MouseCursor::showWaitCursor();
        bool ok = proc.renderFilterToFile (f.withFileExtension ("wav"), err);
        juce::MouseCursor::hideWaitCursor();
        if (! ok) showError ("Render failed", err);
        else setStatus ("Rendered " + f.withFileExtension ("wav").getFullPathName());
    });
}

void MainComponent::applyFilter()
{
    juce::String err;
    juce::MouseCursor::showWaitCursor();
    bool ok = proc.applyFilterToSource (err);
    juce::MouseCursor::hideWaitCursor();
    if (! ok) { showError ("Apply filter", err); return; }
    updateSourceInfo();
    setStatus ("The filtered result is now the sound - paint a new filter to process it again");
}

void MainComponent::batchFilter()
{
    chooser = std::make_unique<juce::FileChooser> ("Folder of sounds to filter", juce::File(), "*");
    chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectDirectories, [this] (const juce::FileChooser& fc)
    {
        auto dir = fc.getResult();
        if (! dir.isDirectory()) return;
        juce::String err;
        juce::MouseCursor::showWaitCursor();
        int n = proc.processFolder (dir, err);
        juce::MouseCursor::hideWaitCursor();
        if (err.isNotEmpty()) showError ("Process folder", err);
        setStatus ("Filtered " + juce::String (n) + " sound(s) into " + dir.getChildFile ("Pictosynth filtered").getFullPathName());
    });
}
