#include "Panels.h"
#include "InstrumentPanel.h"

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

// ========================================================= Amplitude map ====
void AmplitudeMapEditor::paint (juce::Graphics& g)
{
    auto b = getLocalBounds().toFloat();
    g.setColour (juce::Colour (0xff111316)); g.fillRect (b);
    g.setColour (juce::Colours::white.withAlpha (0.18f));
    g.drawHorizontalLine ((int) b.getCentreY(), b.getX(), b.getRight());
    g.setFont (juce::FontOptions (10.0f));
    g.setColour (juce::Colours::grey);
    g.drawText ("+12 dB", 3, 1, 60, 12, juce::Justification::left);
    g.drawText ("low pixels", 3, getHeight() - 13, 80, 12, juce::Justification::left);
    g.drawText ("high pixels", getWidth() - 83, getHeight() - 13, 80, 12, juce::Justification::right);
    juce::Path p;
    for (size_t i = 0; i < curve.size(); ++i)
    {
        float x = b.getWidth() * (float) i / (float) (curve.size() - 1);
        float y = b.getBottom() - curve[i] * b.getHeight();
        if (i == 0) p.startNewSubPath (x, y); else p.lineTo (x, y);
    }
    g.setColour (juce::Colours::limegreen);
    g.strokePath (p, juce::PathStrokeType (1.5f));
    g.setColour (juce::Colours::grey); g.drawRect (b, 1.0f);
}

void AmplitudeMapEditor::drawAt (juce::Point<float> p)
{
    const float W = (float) getWidth(), H = (float) getHeight();
    auto setAt = [&] (float x, float y)
    {
        int i = juce::jlimit (0, (int) curve.size() - 1, juce::roundToInt (x / W * (float) (curve.size() - 1)));
        curve[(size_t) i] = juce::jlimit (0.0f, 1.0f, 1.0f - y / H);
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

void AmplitudeMapEditor::mouseDown (const juce::MouseEvent& e) { last = e.position; drawAt (e.position); }
void AmplitudeMapEditor::mouseDrag (const juce::MouseEvent& e) { drawAt (e.position); }
void AmplitudeMapEditor::mouseUp (const juce::MouseEvent&) { if (onEdited) onEdited (curve); }
void AmplitudeMapEditor::mouseDoubleClick (const juce::MouseEvent&)
{
    std::fill (curve.begin(), curve.end(), 0.5f);
    repaint();
    if (onEdited) onEdited (curve);
}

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
SettingsPanel::SettingsPanel (Document& d, juce::AudioProcessorValueTreeState& params, bool isFilterRoom)
    : doc (d), filterRoom (isFilterRoom)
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

    ampMap.onEdited = [this] (const std::vector<float>& c) { doc.ampMapCurve = c; if (onSoundSettingsChanged) onSoundSettingsChanged(); };
    ampMap.setTooltip ("Gain over pixel height: draw to boost or cut; double-click to reset");
    ampMapOn.onClick = [this] { if (! updating) { doc.ampMapEnabled = ampMapOn.getToggleState(); if (onSoundSettingsChanged) onSoundSettingsChanged(); } };
    ampMapFlat.onClick = [this] { doc.ampMapCurve.assign (64, 0.5f); ampMap.setCurve (doc.ampMapCurve); if (onSoundSettingsChanged) onSoundSettingsChanged(); };
    ampMapTilt.setTooltip ("Roll off high pixels (useful with harmonic tunings)");
    ampMapTilt.onClick = [this]
    {
        for (size_t i = 0; i < 64; ++i) doc.ampMapCurve[i] = 0.5f - 0.35f * (float) i / 63.0f;
        ampMap.setCurve (doc.ampMapCurve);
        if (onSoundSettingsChanged) onSoundSettingsChanged();
    };
    ampGain.slider.setSkewFactorFromMidPoint (100.0);
    ampGain.slider.onValueChange = [this] { if (! updating) { doc.ampMapGain = (float) (ampGain.slider.getValue() / 100.0); if (onSoundSettingsChanged) onSoundSettingsChanged(); } };
    for (juce::Component* c : std::initializer_list<juce::Component*> { &ampMap, &ampMapOn, &ampMapFlat, &ampMapTilt, &ampGain }) addAndMakeVisible (c);

    instrumentPanel = std::make_unique<InstrumentPanel> (doc);
    instrumentPanel->onChanged = [this] { if (onSoundSettingsChanged) onSoundSettingsChanged(); };
    instrumentPanel->onLayoutChanged = [this] { if (onLayoutChanged) onLayoutChanged(); resized(); };
    addAndMakeVisible (*instrumentPanel);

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
             &stereoToggle, &bpm, &ppb, &bpmBeats, &spp, &duration, &ramp, &level, &transpose, &root, &voices, &release })
        addAndMakeVisible (c);
    // Image Filter room: the source sound and what the picture does to it
    loadSourceBtn.onClick = [this] { if (onLoadSource) onLoadSource(); };
    renderFilterBtn.onClick = [this] { if (onRenderFilter) onRenderFilter(); };
    applyFilterBtn.onClick = [this] { if (onApplyFilter) onApplyFilter(); };
    batchFilterBtn.onClick = [this] { if (onBatchFilter) onBatchFilter(); };
    applyFilterBtn.setTooltip ("Filter the loaded sound and keep the result as the new sound (to filter again)");
    batchFilterBtn.setTooltip ("Filter every sound file in a folder into a 'Pictosynth filtered' subfolder");
    sourceInfo.setText ("No sound loaded", juce::dontSendNotification);
    for (auto* l : { &sourceInfo, &filterHelp })
    {
        l->setFont (juce::FontOptions (12.0f));
        l->setColour (juce::Label::textColourId, juce::Colours::lightgrey);
        l->setJustificationType (juce::Justification::topLeft);
    }
    filterHelp.setText ("Each column is a graphic EQ setting, stretched over the whole sound.\n"
                        "Brightness = band gain: 50 % grey passes the sound unchanged, white = +12 dB, black removes the band.\n"
                        "Red = left channel, green = right channel. Rows follow the tuning space; "
                        "frequencies outside the picture follow its bottom and top rows.\n"
                        "Paint while previewing to hear changes live.", juce::dontSendNotification);
    if (filterRoom)
    {
        for (juce::Component* c : std::initializer_list<juce::Component*> { &sourceInfo, &filterHelp, &loadSourceBtn, &renderFilterBtn, &applyFilterBtn, &batchFilterBtn })
            addAndMakeVisible (c);
        for (juce::Component* c : std::initializer_list<juce::Component*> { &bpm, &ppb, &bpmBeats, &spp, &duration, &ampMap, &ampMapOn, &ampMapFlat,
                                                                           &ampMapTilt, &ampGain, &ramp, &level, &transpose, &root, &voices, &release, instrumentPanel.get() })
            c->setVisible (false);
    }
    refresh();
}

SettingsPanel::~SettingsPanel() = default;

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
    ampMap.setCurve (doc.ampMapCurve);
    ampMapOn.setToggleState (doc.ampMapEnabled, juce::dontSendNotification);
    ampGain.slider.setValue (doc.ampMapGain * 100.0, juce::dontSendNotification);
    updating = false;
    instrumentPanel->refresh();
    if (const int ideal = getIdealHeight(); ideal != lastIdealHeight) { lastIdealHeight = ideal; if (onLayoutChanged) onLayoutChanged(); }
}

void SettingsPanel::paint (juce::Graphics& g)
{
    g.fillAll (panelBg);
    g.setColour (headerCol);
    g.setFont (juce::FontOptions (12.0f, juce::Font::bold));
    for (int i = 0; i < headerYs.size() && i < headerNames.size(); ++i)
        g.drawText (headerNames[i], 8, headerYs[i], getWidth() - 16, 16, juce::Justification::left);
}

void SettingsPanel::resized() { layout (true); }
int SettingsPanel::getIdealHeight() { return layout (false); }

int SettingsPanel::layout (bool apply)
{
    if (apply) { headerYs.clear(); headerNames.clear(); }
    auto b = getLocalBounds().reduced (6).withHeight (100000);
    auto set = [&] (juce::Component& c, juce::Rectangle<int> r) { if (apply) c.setBounds (r); };
    auto headerNamed = [&] (const char* name) { if (apply) { headerYs.add (b.getY()); headerNames.add (name); } b.removeFromTop (18); };
    static const char* synthNames[] = { "TUNING SPACE", "PICTURE", "TEMPO / DURATION", "INSTRUMENT", "AMPLITUDE MAP", "PLAYBACK (automatable)" };
    int headerIndex = 0;
    auto header = [&] { headerNamed (synthNames[std::min (headerIndex++, 5)]); };

    header();
    auto row = b.removeFromTop (22);
    set (loadScl, row.removeFromRight (90)); row.removeFromRight (4); set (tuningBox, row);
    b.removeFromTop (2);
    set (master, b.removeFromTop (24));
    set (octave, b.removeFromTop (24));
    b.removeFromTop (8);

    header();
    row = b.removeFromTop (22);
    set (sizeLabel, row.removeFromLeft (44));
    set (widthEd, row.removeFromLeft (56)); row.removeFromLeft (4);
    set (heightEd, row.removeFromLeft (48)); row.removeFromLeft (4);
    set (applySize, row);
    row = b.removeFromTop (22);
    set (scaleToggle, row.removeFromLeft (row.getWidth() / 2));
    set (stereoToggle, row);
    b.removeFromTop (8);

    if (filterRoom)
    {
        headerNamed ("SOURCE SOUND");
        set (sourceInfo, b.removeFromTop (34));
        row = b.removeFromTop (24);
        set (loadSourceBtn, row.removeFromLeft (row.getWidth() / 2).reduced (1, 0)); set (renderFilterBtn, row.reduced (1, 0));
        b.removeFromTop (2);
        row = b.removeFromTop (24);
        set (applyFilterBtn, row.removeFromLeft (row.getWidth() / 2).reduced (1, 0)); set (batchFilterBtn, row.reduced (1, 0));
        b.removeFromTop (10);
        headerNamed ("HOW THE FILTER WORKS");
        set (filterHelp, b.removeFromTop (170));
        return b.getY() + 6;
    }

    header();
    for (auto* s : { &bpm, &ppb, &bpmBeats, &spp, &duration }) set (*s, b.removeFromTop (24));
    b.removeFromTop (8);

    header();
    if (apply) instrumentPanel->setBounds (b.withHeight (10));   // width first, then measure
    const int ih = instrumentPanel->getIdealHeight();
    set (*instrumentPanel, b.removeFromTop (ih));
    b.removeFromTop (8);

    header();
    row = b.removeFromTop (22);
    set (ampMapOn, row.removeFromLeft (60));
    set (ampMapTilt, row.removeFromRight (56)); row.removeFromRight (4);
    set (ampMapFlat, row.removeFromRight (56));
    b.removeFromTop (2);
    set (ampMap, b.removeFromTop (64));
    b.removeFromTop (2);
    set (ampGain, b.removeFromTop (24));
    b.removeFromTop (8);

    header();
    for (auto* s : { &level, &ramp, &transpose, &root, &voices, &release }) set (*s, b.removeFromTop (24));
    return b.getY() + 6;
}
