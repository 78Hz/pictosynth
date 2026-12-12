#include "Panels.h"

static const juce::Colour panelBg (0xff202328), headerCol (0xff9fb7d0);

// ============================================================ Wavetable ====
void WavetableEditor::paint (juce::Graphics& g)
{
    auto b = getLocalBounds().toFloat();
    g.setColour (juce::Colour (0xff111316)); g.fillRect (b);
    g.setColour (juce::Colours::white.withAlpha (0.15f));
    g.drawHorizontalLine ((int) b.getCentreY(), b.getX(), b.getRight());
    if (cycle.empty()) return;
    juce::Path p;
    for (int i = 0; i < (int) b.getWidth(); ++i)
    {
        size_t k = (size_t) (i * (double) cycle.size() / b.getWidth());
        float y = b.getCentreY() - cycle[k] * (b.getHeight() * 0.45f);
        if (i == 0) p.startNewSubPath ((float) i, y); else p.lineTo ((float) i, y);
    }
    g.setColour (juce::Colours::orange);
    g.strokePath (p, juce::PathStrokeType (1.5f));
    g.setColour (juce::Colours::grey);
    g.drawRect (b, 1.0f);
}

void WavetableEditor::drawAt (juce::Point<float> p)
{
    if (cycle.empty()) return;
    auto b = getLocalBounds().toFloat();
    auto setAt = [&] (float x, float y)
    {
        int k = juce::jlimit (0, (int) cycle.size() - 1, (int) (x / b.getWidth() * cycle.size()));
        float v = juce::jlimit (-1.0f, 1.0f, (b.getCentreY() - y) / (b.getHeight() * 0.45f));
        int span = std::max (1, (int) (cycle.size() / b.getWidth()));
        for (int i = 0; i < span && k + i < (int) cycle.size(); ++i) cycle[(size_t) (k + i)] = v;
    };
    float steps = std::max (1.0f, std::abs (p.x - last.x));
    for (float s = 0; s <= steps; s += 1.0f)
    {
        float t = s / steps;
        setAt (last.x + (p.x - last.x) * t, last.y + (p.y - last.y) * t);
    }
    last = p;
    repaint();
}

void WavetableEditor::mouseDown (const juce::MouseEvent& e) { last = e.position; drawAt (e.position); }
void WavetableEditor::mouseDrag (const juce::MouseEvent& e) { drawAt (e.position); }
void WavetableEditor::mouseUp (const juce::MouseEvent&) { if (onEdited) onEdited (cycle); }

// ============================================================== helpers ====
LabeledSlider::LabeledSlider (const juce::String& name, double lo, double hi, double step)
{
    label.setText (name, juce::dontSendNotification);
    label.setFont (juce::FontOptions (12.0f));
    label.setColour (juce::Label::textColourId, juce::Colours::lightgrey);
    slider.setRange (lo, hi, step);
    slider.setSliderStyle (juce::Slider::LinearHorizontal);
    slider.setTextBoxStyle (juce::Slider::TextBoxRight, false, 56, 18);
    addAndMakeVisible (label);
    addAndMakeVisible (slider);
}

void LabeledSlider::resized()
{
    auto b = getLocalBounds();
    label.setBounds (b.removeFromLeft (64));
    slider.setBounds (b);
}

// =========================================================== Tool panel ====
ToolPanel::ToolPanel (Document& d, CanvasView& v) : doc (d), view (v)
{
    for (int i = 0; i <= (int) ps::BrushType::NumBrushes; ++i)
    {
        auto name = i == (int) ps::BrushType::NumBrushes ? juce::String ("Select")
                                                         : juce::String (ps::brushName ((ps::BrushType) i)).upToFirstOccurrenceOf (" (", false, false);
        auto* b = toolButtons.add (new juce::TextButton (name));
        b->setClickingTogglesState (true);
        b->setRadioGroupId (1001);
        b->setColour (juce::TextButton::buttonOnColourId, juce::Colour (0xff3c6e9e));
        b->onClick = [this, i] { if (toolButtons[i]->getToggleState()) selectBrush (i); };
        addAndMakeVisible (b);
    }
    toolButtons[0]->setToggleState (true, juce::dontSendNotification);

    modeBox.addItemList ({ "Dot", "Line", "Repeat" }, 1);
    modeBox.setSelectedId (2, juce::dontSendNotification);
    for (int i = 0; i < (int) ps::TransferMode::NumModes; ++i)
        transferBox.addItem (ps::transferModeName ((ps::TransferMode) i), i + 1);
    transferBox.setSelectedId (1, juce::dontSendNotification);
    modeBox.onChange = transferBox.onChange = [this] { syncBrush(); };
    addAndMakeVisible (modeBox); addAndMakeVisible (transferBox);

    width.slider.setValue (4, juce::dontSendNotification);
    height.slider.setValue (1, juce::dontSendNotification);
    brightness.slider.setValue (1.0, juce::dontSendNotification);
    pan.slider.setValue (0.0, juce::dontSendNotification);
    filterGain.slider.setValue (0.5, juce::dontSendNotification);
    gridX.slider.setValue (8, juce::dontSendNotification);
    gridY.slider.setValue (1, juce::dontSendNotification);
    repeat.slider.setValue (32, juce::dontSendNotification);
    for (auto* s : { &width, &height, &brightness, &pan, &filterGain, &gridX, &gridY, &repeat })
    {
        s->slider.onValueChange = [this] { syncBrush(); };
        addAndMakeVisible (*s);
    }
    snap.onClick = [this] { syncBrush(); };
    addAndMakeVisible (snap);

    layerBox.onChange = [this]
    {
        int id = layerBox.getSelectedId();
        if (id <= 0) return;
        doc.canvas.activeLayer = id == 1 ? -1 : id - 2;
        layerVisible.setToggleState (doc.canvas.activeLayer < 0 || doc.canvas.layers[(size_t) doc.canvas.activeLayer].visible,
                                     juce::dontSendNotification);
    };
    layerVisible.onClick = [this]
    {
        if (auto* L = doc.activeLayerPtr()) { L->visible = layerVisible.getToggleState(); doc.changed(); }
    };
    newLayer.onClick = [this] { doc.pushUndo(); doc.canvas.addLayer ("Layer " + std::to_string (doc.canvas.layers.size() + 1)); doc.changed(); };
    dupLayer.onClick = [this] { if (doc.canvas.activeLayer >= 0) { doc.pushUndo(); doc.canvas.duplicateLayer (doc.canvas.activeLayer); doc.changed(); } };
    mergeLayer.onClick = [this] { if (doc.canvas.activeLayer > 0) { doc.pushUndo(); doc.canvas.mergeDown (doc.canvas.activeLayer); doc.changed(); } };
    delLayer.onClick = [this] { if (doc.canvas.activeLayer >= 0 && doc.canvas.layers.size() > 1) { doc.pushUndo(); doc.canvas.deleteLayer (doc.canvas.activeLayer); doc.changed(); } };
    for (juce::Component* c : { (juce::Component*) &layerBox, (juce::Component*) &layerVisible, (juce::Component*) &newLayer,
                                (juce::Component*) &dupLayer, (juce::Component*) &mergeLayer, (juce::Component*) &delLayer })
        addAndMakeVisible (c);
    layerVisible.setToggleState (true, juce::dontSendNotification);
    refreshLayers();
    syncBrush();
}

void ToolPanel::selectBrush (int index)
{
    if (! juce::isPositiveAndBelow (index, toolButtons.size())) return;
    toolButtons[index]->setToggleState (true, juce::dontSendNotification);
    view.selectTool = index == (int) ps::BrushType::NumBrushes;
    if (! view.selectTool) view.brush.type = (ps::BrushType) index;
    view.setMouseCursor (view.selectTool ? juce::MouseCursor::NormalCursor : juce::MouseCursor::CrosshairCursor);
    syncBrush();
}

void ToolPanel::refreshLayers()
{
    layerBox.clear (juce::dontSendNotification);
    layerBox.addItem ("Grid layer (blue)", 1);
    for (size_t i = 0; i < doc.canvas.layers.size(); ++i)
        layerBox.addItem (juce::String (doc.canvas.layers[i].name), (int) i + 2);
    layerBox.setSelectedId (doc.canvas.activeLayer < 0 ? 1 : doc.canvas.activeLayer + 2, juce::dontSendNotification);
    if (auto* L = doc.activeLayerPtr()) layerVisible.setToggleState (L->visible, juce::dontSendNotification);
}

void ToolPanel::setColourFromPick (float r, float g)
{
    float m = std::max (r, g);
    brightness.slider.setValue (m, juce::dontSendNotification);
    if (m > 0) pan.slider.setValue (juce::jlimit (-1.0f, 1.0f, (g - r) / m), juce::dontSendNotification);
    syncBrush();
}

void ToolPanel::syncBrush()
{
    auto& b = view.brush;
    b.mode = (ps::BrushMode) (modeBox.getSelectedId() - 1);
    b.transfer = (ps::TransferMode) (transferBox.getSelectedId() - 1);
    b.width = (int) width.slider.getValue();
    b.height = (int) height.slider.getValue();
    b.intensity = (float) brightness.slider.getValue();
    const float p = (float) pan.slider.getValue();
    b.red = std::min (1.0f, 1.0f - p);
    b.green = std::min (1.0f, 1.0f + p);
    b.filterGain = (float) filterGain.slider.getValue();
    b.snapToGrid = snap.getToggleState();
    b.gridX = (int) gridX.slider.getValue();
    b.gridY = (int) gridY.slider.getValue();
    b.repeatInterval = (int) repeat.slider.getValue();
    filterGain.setEnabled (b.type == ps::BrushType::Filter);
    repaint (swatch);
}

void ToolPanel::paint (juce::Graphics& g)
{
    g.fillAll (panelBg);
    auto& b = view.brush;
    auto c = doc.canvas.isStereo() ? juce::Colour::fromFloatRGBA (b.red * b.intensity, b.green * b.intensity, 0, 1)
                                   : juce::Colour::fromFloatRGBA (b.intensity, b.intensity, b.intensity, 1);
    g.setColour (c); g.fillRect (swatch);
    g.setColour (juce::Colours::grey); g.drawRect (swatch);
    g.setColour (headerCol);
    g.setFont (juce::FontOptions (12.0f, juce::Font::bold));
    g.drawText ("BRUSHES", 8, 4, 120, 16, juce::Justification::left);
}

void ToolPanel::resized()
{
    auto b = getLocalBounds().reduced (6);
    b.removeFromTop (18);
    const int bh = 22, cols = 2;
    const int bw = b.getWidth() / cols;
    int rows = (toolButtons.size() + cols - 1) / cols;
    auto grid = b.removeFromTop (rows * bh);
    for (int i = 0; i < toolButtons.size(); ++i)
        toolButtons[i]->setBounds (grid.getX() + (i % cols) * bw, grid.getY() + (i / cols) * bh, bw - 2, bh - 2);
    b.removeFromTop (6);
    auto row = b.removeFromTop (22);
    modeBox.setBounds (row.removeFromLeft (row.getWidth() / 2 - 2)); row.removeFromLeft (4); transferBox.setBounds (row);
    b.removeFromTop (4);
    for (auto* s : { &width, &height, &brightness, &pan, &filterGain })
        s->setBounds (b.removeFromTop (24));
    swatch = b.removeFromTop (16).reduced (0, 2);
    b.removeFromTop (4);
    snap.setBounds (b.removeFromTop (22));
    for (auto* s : { &gridX, &gridY, &repeat }) s->setBounds (b.removeFromTop (24));
    b.removeFromTop (10);
    layerBox.setBounds (b.removeFromTop (22));
    b.removeFromTop (2);
    layerVisible.setBounds (b.removeFromTop (22));
    row = b.removeFromTop (22);
    int w4 = row.getWidth() / 4;
    for (auto* btn : { &newLayer, &dupLayer, &mergeLayer, &delLayer }) btn->setBounds (row.removeFromLeft (w4).reduced (1, 0));
}

// ======================================================= Settings panel ====
SettingsPanel::SettingsPanel (Document& d, juce::AudioProcessorValueTreeState& params) : doc (d)
{
    for (int i = 0; i < (int) ps::TuningType::NumTypes; ++i)
        tuningBox.addItem (ps::Tuning::typeName ((ps::TuningType) i), i + 1);
    tuningBox.onChange = [this]
    {
        if (updating) return;
        auto t = (ps::TuningType) (tuningBox.getSelectedId() - 1);
        if (t == ps::TuningType::Custom) { if (onLoadScl) onLoadScl(); refresh(); return; }
        doc.tuning.setType (t);
        if (onSoundSettingsChanged) onSoundSettingsChanged();
    };
    loadScl.onClick = [this] { if (onLoadScl) onLoadScl(); };

    master.slider.textFromValueFunction = [] (double v)
    {
        double hz = ps::Tuning::noteNameToHz ((int) v);
        return juce::String (ps::Tuning::noteName (hz)) + " " + juce::String (hz, hz < 100 ? 2 : 1);
    };
    master.slider.setTextBoxStyle (juce::Slider::TextBoxRight, false, 86, 18);
    master.slider.onValueChange = [this]
    {
        if (updating) return;
        doc.tuning.masterHz = ps::Tuning::noteNameToHz ((int) master.slider.getValue());
        if (onSoundSettingsChanged) onSoundSettingsChanged();
    };
    octave.slider.onValueChange = [this]
    {
        if (updating) return;
        doc.tuning.octaveOffset = (int) octave.slider.getValue();
        if (onSoundSettingsChanged) onSoundSettingsChanged();
    };

    sizeLabel.setText ("W x H", juce::dontSendNotification);
    sizeLabel.setColour (juce::Label::textColourId, juce::Colours::lightgrey);
    widthEd.setInputRestrictions (5, "0123456789");
    heightEd.setInputRestrictions (4, "0123456789");
    applySize.onClick = [this]
    {
        int w = widthEd.getText().getIntValue(), h = heightEd.getText().getIntValue();
        if (w < 1 || h < 1 || w > 32768 || h > 4096) { refresh(); return; }
        doc.resizeCanvas (w, h, scaleToggle.getToggleState());
        if (onPictureResized) onPictureResized();
    };
    stereoToggle.onClick = [this]
    {
        if (updating) return;
        doc.setStereo (stereoToggle.getToggleState());
        if (onPictureResized) onPictureResized();
    };

    bpm.slider.onValueChange = [this] { tempoEdited (0); };
    ppb.slider.onValueChange = [this] { tempoEdited (1); };
    bpmBeats.slider.onValueChange = [this] { tempoEdited (2); };
    spp.slider.onValueChange = [this] { tempoEdited (3); };
    duration.slider.onValueChange = [this] { tempoEdited (4); };
    for (auto* s : { &bpm, &spp, &duration }) s->slider.setSkewFactorFromMidPoint (s == &bpm ? 120.0 : s == &spp ? 1000.0 : 10.0);

    for (int i = 0; i < (int) ps::Wavetable::Preset::NumPresets; ++i)
        waveBox.addItem (ps::Wavetable::presetName ((ps::Wavetable::Preset) i), i + 1);
    waveBox.addItem ("Custom (drawn)", 100);
    waveBox.onChange = [this]
    {
        if (updating || waveBox.getSelectedId() == 100) return;
        int idx = waveBox.getSelectedId() - 1;
        doc.setWavetable (ps::Wavetable::preset ((ps::Wavetable::Preset) idx), idx);
        waveEditor.setCycle (doc.wavetable->cycle());
        if (onSoundSettingsChanged) onSoundSettingsChanged();
    };
    waveEditor.onEdited = [this] (const std::vector<float>& c)
    {
        doc.setWavetable (c, -1);
        waveEditor.setCycle (doc.wavetable->cycle());
        updating = true; waveBox.setSelectedId (100, juce::dontSendNotification); updating = false;
        if (onSoundSettingsChanged) onSoundSettingsChanged();
    };
    auto editOp = [this] (std::function<void (std::vector<float>&)> fn)
    {
        auto c = doc.wavetable->cycle();
        fn (c);
        waveEditor.onEdited (c);
    };
    normBtn.onClick = [editOp] { editOp ([] (auto& c) { ps::Wavetable::normalise (c); }); };
    revBtn.onClick  = [editOp] { editOp ([] (auto& c) { ps::Wavetable::reverse (c); }); };
    lpBtn.onClick   = [editOp] { editOp ([] (auto& c) { ps::Wavetable::lowPass (c); }); };
    hpBtn.onClick   = [editOp] { editOp ([] (auto& c) { ps::Wavetable::highPass (c); }); };
    joinBtn.onClick = [editOp] { editOp ([] (auto& c) { ps::Wavetable::smoothJoin (c); }); };

    phaseBox.addItemList ({ "Phase: None", "Phase: Small Mono", "Phase: Large Mono", "Phase: Small Stereo", "Phase: Large Stereo" }, 1);
    phaseBox.onChange = [this]
    {
        if (updating) return;
        doc.phaseMode = (ps::PhaseMode) (phaseBox.getSelectedId() - 1);
        if (onSoundSettingsChanged) onSoundSettingsChanged();
    };
    // Automatable playback parameters
    using SA = juce::AudioProcessorValueTreeState::SliderAttachment;
    attachments.add (new SA (params, "declick", ramp.slider));
    attachments.add (new SA (params, "level", level.slider));
    attachments.add (new SA (params, "transpose", transpose.slider));
    attachments.add (new SA (params, "root", root.slider));
    attachments.add (new SA (params, "voices", voices.slider));
    attachments.add (new SA (params, "release", release.slider));
    root.slider.textFromValueFunction = [] (double v) { return juce::MidiMessage::getMidiNoteName ((int) v, true, true, 3); };
    root.slider.updateText();
    root.slider.setTooltip ("MIDI note that plays the picture at its painted pitch (MIDI notes mode)");

    for (juce::Component* c : std::initializer_list<juce::Component*> {
             &tuningBox, &loadScl, &master, &octave, &sizeLabel, &widthEd, &heightEd, &scaleToggle, &applySize,
             &stereoToggle, &bpm, &ppb, &bpmBeats, &spp, &duration, &waveBox, &waveEditor, &normBtn, &revBtn,
             &lpBtn, &hpBtn, &joinBtn, &phaseBox, &ramp, &level, &transpose, &root, &voices, &release })
        addAndMakeVisible (c);
    refresh();
}

void SettingsPanel::tempoEdited (int which)
{
    if (updating) return;
    auto& tb = doc.timeBase;
    const int w = doc.canvas.width();
    switch (which)
    {
        case 0: tb.setBpm (bpm.slider.getValue()); break;
        case 1: { double b = tb.bpm(); tb.pixelsPerBeat = (int) ppb.slider.getValue(); tb.setBpm (b); break; }  // keep BPM
        case 2: tb.beatsPerMeasure = (int) bpmBeats.slider.getValue(); break;
        case 3: tb.spp = spp.slider.getValue(); break;
        case 4: tb.setDuration (duration.slider.getValue(), w); break;
        default: break;
    }
    refresh();
    if (onSoundSettingsChanged) onSoundSettingsChanged();
}

void SettingsPanel::refresh()
{
    updating = true;
    tuningBox.setSelectedId ((int) doc.tuning.getType() + 1, juce::dontSendNotification);
    double midi = 69.0 + 12.0 * std::log2 (doc.tuning.masterHz / 440.0);
    master.slider.setValue (std::round (midi), juce::dontSendNotification);
    master.slider.updateText();
    octave.slider.setValue (doc.tuning.octaveOffset, juce::dontSendNotification);
    widthEd.setText (juce::String (doc.canvas.width()), false);
    heightEd.setText (juce::String (doc.canvas.height()), false);
    stereoToggle.setToggleState (doc.canvas.isStereo(), juce::dontSendNotification);
    auto& tb = doc.timeBase;
    bpm.slider.setValue (tb.bpm(), juce::dontSendNotification);
    ppb.slider.setValue (tb.pixelsPerBeat, juce::dontSendNotification);
    bpmBeats.slider.setValue (tb.beatsPerMeasure, juce::dontSendNotification);
    spp.slider.setValue (tb.spp, juce::dontSendNotification);
    duration.slider.setValue (tb.secondsForWidth (doc.canvas.width()), juce::dontSendNotification);
    waveBox.setSelectedId (doc.wavePreset < 0 ? 100 : doc.wavePreset + 1, juce::dontSendNotification);
    waveEditor.setCycle (doc.wavetable->cycle());
    phaseBox.setSelectedId ((int) doc.phaseMode + 1, juce::dontSendNotification);
    updating = false;
}

void SettingsPanel::paint (juce::Graphics& g)
{
    g.fillAll (panelBg);
    g.setColour (headerCol);
    g.setFont (juce::FontOptions (12.0f, juce::Font::bold));
    const char* names[] = { "TUNING SPACE", "PICTURE", "TEMPO / DURATION", "INSTRUMENT: WAVESYNTH", "PLAYBACK (automatable)" };
    for (int i = 0; i < headerYs.size() && i < 5; ++i)
        g.drawText (names[i], 8, headerYs[i], getWidth() - 16, 16, juce::Justification::left);
}

void SettingsPanel::resized()
{
    headerYs.clear();
    auto b = getLocalBounds().reduced (6);
    auto header = [&] { headerYs.add (b.getY()); b.removeFromTop (18); };

    header();
    auto row = b.removeFromTop (22);
    loadScl.setBounds (row.removeFromRight (90)); row.removeFromRight (4); tuningBox.setBounds (row);
    b.removeFromTop (2);
    master.setBounds (b.removeFromTop (24));
    octave.setBounds (b.removeFromTop (24));
    b.removeFromTop (8);

    header();
    row = b.removeFromTop (22);
    sizeLabel.setBounds (row.removeFromLeft (44));
    widthEd.setBounds (row.removeFromLeft (56)); row.removeFromLeft (4);
    heightEd.setBounds (row.removeFromLeft (48)); row.removeFromLeft (4);
    applySize.setBounds (row);
    row = b.removeFromTop (22);
    scaleToggle.setBounds (row.removeFromLeft (row.getWidth() / 2));
    stereoToggle.setBounds (row);
    b.removeFromTop (8);

    header();
    for (auto* s : { &bpm, &ppb, &bpmBeats, &spp, &duration }) s->setBounds (b.removeFromTop (24));
    b.removeFromTop (8);

    header();
    waveBox.setBounds (b.removeFromTop (22));
    b.removeFromTop (4);
    waveEditor.setBounds (b.removeFromTop (80));
    b.removeFromTop (2);
    row = b.removeFromTop (22);
    int w5 = row.getWidth() / 5;
    for (auto* btn : { &normBtn, &revBtn, &lpBtn, &hpBtn, &joinBtn }) btn->setBounds (row.removeFromLeft (w5).reduced (1, 0));
    b.removeFromTop (4);
    phaseBox.setBounds (b.removeFromTop (22));
    b.removeFromTop (2);
    b.removeFromTop (8);

    header();
    for (auto* s : { &level, &ramp, &transpose, &root, &voices, &release }) s->setBounds (b.removeFromTop (24));
}
