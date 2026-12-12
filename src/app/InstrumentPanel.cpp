#include "InstrumentPanel.h"

using IT = ps::InstrumentType;

static juce::String noteText (double v) { return juce::MidiMessage::getMidiNoteName ((int) v, true, true, 3); }

// ============================================================= SampleView ====
void SampleView::setSample (std::shared_ptr<const ps::SampleData> s, int crossfadeSamples, bool showNatural)
{
    sample = std::move (s); xf = crossfadeSamples; natural = showNatural;
    repaint();
}

void SampleView::paint (juce::Graphics& g)
{
    auto b = getLocalBounds().toFloat();
    g.setColour (juce::Colour (0xff111316)); g.fillRect (b);
    g.setColour (juce::Colours::grey); g.drawRect (b, 1.0f);
    if (! sample || sample->length() < 2)
    {
        g.setColour (juce::Colours::grey);
        g.setFont (juce::FontOptions (12.0f));
        g.drawText ("no sample", getLocalBounds(), juce::Justification::centred);
        return;
    }
    const int n = sample->length(), w = getWidth();
    const float mid = b.getCentreY(), hh = b.getHeight() * 0.45f;
    g.setColour (juce::Colours::orange.withAlpha (0.85f));
    for (int x = 0; x < w; ++x)
    {
        int a = (int) ((juce::int64) x * n / w), e = std::max (a + 1, (int) ((juce::int64) (x + 1) * n / w));
        float lo = 0, hi = 0;
        for (int i = a; i < e && i < n; ++i) { lo = std::min (lo, sample->left[(size_t) i]); hi = std::max (hi, sample->left[(size_t) i]); }
        g.drawVerticalLine (x, mid - hi * hh, mid - lo * hh + 1);
    }
    auto xAt = [&] (int s) { return (float) s / n * w; };
    g.setColour (juce::Colours::lightblue.withAlpha (0.35f));
    if (natural && sample->loopStart >= 0 && sample->loopEnd > sample->loopStart)
        g.fillRect (juce::Rectangle<float> (xAt (sample->loopStart), 0, xAt (sample->loopEnd) - xAt (sample->loopStart), b.getHeight()));
    if (xf > 0)
        g.fillRect (juce::Rectangle<float> (xAt (n - xf), 0, xAt (n) - xAt (n - xf), b.getHeight()));
}

// ======================================================== InstrumentPanel ====
InstrumentPanel::InstrumentPanel (Document& d) : doc (d)
{
    for (int i = 0; i < (int) IT::NumTypes; ++i) typeBox.addItem (ps::instrumentTypeName ((IT) i), i + 1);
    typeBox.onChange = [this]
    {
        if (updating) return;
        edit ([this] (ps::Instrument& in) { in.type = (IT) (typeBox.getSelectedId() - 1); });
        refresh();
        if (onLayoutChanged) onLayoutChanged();
    };

    auto bindSlider = [this] (LabeledSlider& s, std::function<void (ps::Instrument&, double)> fn)
    {
        s.slider.onValueChange = [this, &s, fn] { if (! updating) edit ([&] (ps::Instrument& in) { fn (in, s.slider.getValue()); }); };
    };
    bindSlider (gain, [] (auto& in, double v) { in.gain = (float) (v / 100.0); });
    bindSlider (attack, [] (auto& in, double v) { in.attackMs = (float) v; });
    bindSlider (release, [] (auto& in, double v) { in.releaseMs = (float) v; });
    for (auto* s : { &attack, &release, &sweepMs, &abAttack, &crossfade }) s->slider.setSkewFactorFromMidPoint (s == &crossfade ? 100.0 : 300.0);
    gain.slider.setSkewFactorFromMidPoint (100.0);
    gain.slider.setTooltip ("100% = 0 dB");

    // ---- wavetable
    for (int i = 0; i < (int) ps::Wavetable::Preset::NumPresets; ++i)
        waveBox.addItem (ps::Wavetable::presetName ((ps::Wavetable::Preset) i), i + 1);
    waveBox.addItem ("Custom (drawn)", 100);
    waveBox.onChange = [this]
    {
        if (updating || waveBox.getSelectedId() == 100) return;
        int idx = waveBox.getSelectedId() - 1;
        doc.setWavetable (ps::Wavetable::preset ((ps::Wavetable::Preset) idx), idx);
        waveEditor.setCycle (doc.instrument.table->cycle());
        if (onChanged) onChanged();
    };
    waveEditor.onEdited = [this] (const std::vector<float>& c)
    {
        doc.setWavetable (c, -1);
        waveEditor.setCycle (doc.instrument.table->cycle());
        updating = true; waveBox.setSelectedId (100, juce::dontSendNotification); updating = false;
        if (onChanged) onChanged();
    };
    auto editOp = [this] (std::function<void (std::vector<float>&)> fn)
    {
        auto c = doc.instrument.table->cycle();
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
        if (onChanged) onChanged();
    };

    // ---- GrainSynth
    for (int i = 0; i < (int) ps::GrainShape::NumShapes; ++i) grainShapeBox.addItem (juce::String ("Grain: ") + ps::grainShapeName ((ps::GrainShape) i), i + 1);
    grainShapeBox.onChange = [this] { if (! updating) edit ([this] (auto& in) { in.grainShape = (ps::GrainShape) (grainShapeBox.getSelectedId() - 1); }); };
    formant.slider.setSkewFactorFromMidPoint (2.0);
    formant.slider.setTooltip ("Frequency of the wavetable inside each grain, relative to the note");
    bandwidth.slider.setTooltip ("Grain length as a fraction of the period: short grains = richer, wider sound");
    sweepOct.slider.setTooltip ("Formant starts this many octaves away and settles over Sweep ms");
    bindSlider (formant, [] (auto& in, double v) { in.formant = (float) v; });
    bindSlider (bandwidth, [] (auto& in, double v) { in.bandwidth = (float) v; });
    bindSlider (sweepOct, [] (auto& in, double v) { in.sweepOctaves = (float) v; });
    bindSlider (sweepMs, [] (auto& in, double v) { in.sweepMs = (float) v; });

    // ---- MultiWave
    for (int i = 0; i < (int) ps::MultiWaveMode::NumModes; ++i) mwModeBox.addItem (ps::multiWaveModeName ((ps::MultiWaveMode) i), i + 1);
    mwModeBox.onChange = [this] { if (! updating) edit ([this] (auto& in) { in.mwMode = (ps::MultiWaveMode) (mwModeBox.getSelectedId() - 1); }); };
    for (int k = 0; k < 3; ++k)
    {
        const juce::String letter = juce::String::charToString ((juce::juce_wchar) ('A' + k));
        for (int i = 0; i < (int) ps::Wavetable::Preset::NumPresets; ++i)
            oscWave[k].addItem (letter + ": " + ps::Wavetable::presetName ((ps::Wavetable::Preset) i), i + 1);
        oscWave[k].onChange = [this, k]
        {
            if (updating) return;
            int idx = oscWave[k].getSelectedId() - 1;
            edit ([idx, k] (auto& in)
            {
                in.osc[(size_t) k].wavePreset = idx;
                in.osc[(size_t) k].table = std::make_shared<ps::Wavetable> (ps::Wavetable::preset ((ps::Wavetable::Preset) idx));
            });
        };
        bindSlider (oscLevel[k], [k] (auto& in, double v) { in.osc[(size_t) k].level = (float) v; });
        bindSlider (oscRatio[k], [k] (auto& in, double v) { in.osc[(size_t) k].ratio = (float) (v / 100.0); });
        bindSlider (oscDetune[k], [k] (auto& in, double v) { in.osc[(size_t) k].detuneCents = (float) v; });
        oscRatio[k].slider.setSkewFactorFromMidPoint (100.0);
        oscRatio[k].slider.setTooltip ("Pitch relative to the note: 50% = octave down, 200% = octave up");
    }
    bindSlider (modAmount, [] (auto& in, double v) { in.modAmount = (float) v; });
    bindSlider (abAttack, [] (auto& in, double v) { in.abAttackMs = (float) v; });
    modAmount.slider.setTooltip ("FM index / phase distortion / drive / pulse width / fuzz, depending on the mode");

    // ---- Sampler / MultiSampler
    loadBtn.onClick = [this] { chooseSamples (false, 0); };
    addBtn.onClick = [this] { chooseSamples (true, -1); };
    addBtn.setTooltip ("Add samples; note names in file names (e.g. Piano C3.wav) set their pitch");
    replaceBtn.onClick = [this] { if (selectedZone() >= 0) chooseSamples (false, selectedZone()); };
    removeBtn.onClick = [this]
    {
        int z = selectedZone();
        if (z < 0) return;
        doc.pushUndo();
        doc.instrument.zones.erase (doc.instrument.zones.begin() + z);
        doc.changed();
    };
    autoBtn.onClick = [this] { doc.pushUndo(); doc.instrument.autoRanges(); doc.changed(); };
    sampleInfo.setFont (juce::FontOptions (12.0f));
    sampleInfo.setColour (juce::Label::textColourId, juce::Colours::lightgrey);
    sampleInfo.setMinimumHorizontalScale (0.7f);
    zoneList.setRowHeight (18);
    zoneList.setColour (juce::ListBox::backgroundColourId, juce::Colour (0xff111316));
    for (auto* s : { &rootNote, &lowNote, &highNote })
    {
        s->slider.textFromValueFunction = noteText;
        s->slider.updateText();
    }
    rootNote.slider.setTooltip ("Pitch of the recording: the sample plays unchanged on rows at this pitch");
    auto zoneEdit = [this] (std::function<void (ps::SampleZone&, int)> fn, LabeledSlider& s)
    {
        s.slider.onValueChange = [this, fn, &s]
        {
            if (updating) return;
            int z = doc.instrument.type == IT::Sampler ? 0 : selectedZone();
            if (z < 0 || z >= (int) doc.instrument.zones.size()) return;
            fn (doc.instrument.zones[(size_t) z], (int) s.slider.getValue());
            zoneList.repaint();
            if (onChanged) onChanged();
        };
    };
    zoneEdit ([] (ps::SampleZone& z, int v) { z.rootNote = v; }, rootNote);
    zoneEdit ([] (ps::SampleZone& z, int v) { z.lowNote = v; z.highNote = std::max (z.highNote, v); }, lowNote);
    zoneEdit ([] (ps::SampleZone& z, int v) { z.highNote = v; z.lowNote = std::min (z.lowNote, v); }, highNote);
    for (int i = 0; i < (int) ps::LoopMode::NumModes; ++i) loopBox.addItem (ps::loopModeName ((ps::LoopMode) i), i + 1);
    loopBox.onChange = [this] { if (! updating) { edit ([this] (auto& in) { in.loopMode = (ps::LoopMode) (loopBox.getSelectedId() - 1); }); refresh(); } };
    bindSlider (crossfade, [] (auto& in, double v) { in.crossfadeMs = (float) v; });

    for (juce::Component* c : std::initializer_list<juce::Component*> {
             &typeBox, &gain, &attack, &release, &waveBox, &phaseBox, &waveEditor, &normBtn, &revBtn, &lpBtn, &hpBtn, &joinBtn,
             &grainShapeBox, &formant, &bandwidth, &sweepOct, &sweepMs, &mwModeBox, &modAmount, &abAttack,
             &loadBtn, &addBtn, &replaceBtn, &removeBtn, &autoBtn, &sampleInfo, &zoneList, &rootNote, &lowNote, &highNote,
             &loopBox, &crossfade, &sampleView })
        addChildComponent (c);
    for (int k = 0; k < 3; ++k) { addChildComponent (oscWave[k]); addChildComponent (oscLevel[k]); addChildComponent (oscRatio[k]); addChildComponent (oscDetune[k]); }
    refresh();
}

InstrumentPanel::~InstrumentPanel() { zoneList.setModel (nullptr); }

void InstrumentPanel::edit (const std::function<void (ps::Instrument&)>& fn)
{
    fn (doc.instrument);
    if (onChanged) onChanged();
}

int InstrumentPanel::selectedZone() const
{
    int r = zoneList.getSelectedRow();
    return (r >= 0 && r < (int) doc.instrument.zones.size()) ? r : -1;
}

void InstrumentPanel::chooseSamples (bool multi, int replaceZone)
{
    chooser = std::make_unique<juce::FileChooser> (multi ? "Add samples (note names in file names set their pitch)" : "Load sample",
                                                   juce::File(), doc.formats.getWildcardForAllFormats());
    auto chooserFlags = juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles
               | (multi ? juce::FileBrowserComponent::canSelectMultipleItems : 0);
    chooser->launchAsync (chooserFlags, [this, multi, replaceZone] (const juce::FileChooser& fc)
    {
        juce::String err;
        auto files = fc.getResults();
        if (files.isEmpty()) return;
        if (multi) doc.addSamples (files, err);
        else if (doc.instrument.type == IT::Sampler) doc.loadSample (files[0], 0, err);
        else doc.loadSample (files[0], replaceZone, err);
        if (err.isNotEmpty())
            juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::WarningIcon, "Samples", err);
    });
}

// ---- zone list
int InstrumentPanel::getNumRows() { return (int) doc.instrument.zones.size(); }

void InstrumentPanel::paintListBoxItem (int row, juce::Graphics& g, int w, int h, bool selected)
{
    if (row < 0 || row >= (int) doc.instrument.zones.size()) return;
    auto& z = doc.instrument.zones[(size_t) row];
    if (selected) g.fillAll (juce::Colour (0xff3c6e9e));
    g.setColour (juce::Colours::white);
    g.setFont (juce::FontOptions (12.0f));
    juce::String t = noteText (z.rootNote) + "  [" + noteText (z.lowNote) + "-" + noteText (z.highNote) + "]  "
                   + (z.sample ? juce::String (z.sample->name) : juce::String ("-"));
    g.drawText (t, 4, 0, w - 8, h, juce::Justification::centredLeft, true);
}

void InstrumentPanel::selectedRowsChanged (int) { refresh(); }

// ---- refresh / layout
void InstrumentPanel::refresh()
{
    updating = true;
    const auto& in = doc.instrument;
    typeBox.setSelectedId ((int) in.type + 1, juce::dontSendNotification);
    gain.slider.setValue (in.gain * 100.0, juce::dontSendNotification);
    attack.slider.setValue (in.attackMs, juce::dontSendNotification);
    release.slider.setValue (in.releaseMs, juce::dontSendNotification);
    waveBox.setSelectedId (in.wavePreset < 0 ? 100 : in.wavePreset + 1, juce::dontSendNotification);
    if (in.table) waveEditor.setCycle (in.table->cycle());
    phaseBox.setSelectedId ((int) doc.phaseMode + 1, juce::dontSendNotification);
    grainShapeBox.setSelectedId ((int) in.grainShape + 1, juce::dontSendNotification);
    formant.slider.setValue (in.formant, juce::dontSendNotification);
    bandwidth.slider.setValue (in.bandwidth, juce::dontSendNotification);
    sweepOct.slider.setValue (in.sweepOctaves, juce::dontSendNotification);
    sweepMs.slider.setValue (in.sweepMs, juce::dontSendNotification);
    mwModeBox.setSelectedId ((int) in.mwMode + 1, juce::dontSendNotification);
    for (int k = 0; k < 3; ++k)
    {
        auto& o = in.osc[(size_t) k];
        oscWave[k].setSelectedId (o.wavePreset < 0 ? 1 : o.wavePreset + 1, juce::dontSendNotification);
        oscLevel[k].slider.setValue (o.level, juce::dontSendNotification);
        oscRatio[k].slider.setValue (o.ratio * 100.0, juce::dontSendNotification);
        oscDetune[k].slider.setValue (o.detuneCents, juce::dontSendNotification);
    }
    modAmount.slider.setValue (in.modAmount, juce::dontSendNotification);
    abAttack.slider.setValue (in.abAttackMs, juce::dontSendNotification);
    loopBox.setSelectedId ((int) in.loopMode + 1, juce::dontSendNotification);
    crossfade.slider.setValue (in.crossfadeMs, juce::dontSendNotification);

    zoneList.updateContent();
    int z = in.type == IT::Sampler ? 0 : selectedZone();
    if (in.type == IT::MultiSampler && z < 0 && ! in.zones.empty()) { zoneList.selectRow (0, false, true); z = 0; }
    const ps::SampleZone* zone = (z >= 0 && z < (int) in.zones.size()) ? &in.zones[(size_t) z] : nullptr;
    if (zone)
    {
        rootNote.slider.setValue (zone->rootNote, juce::dontSendNotification);
        lowNote.slider.setValue (zone->lowNote, juce::dontSendNotification);
        highNote.slider.setValue (zone->highNote, juce::dontSendNotification);
    }
    for (auto* s : { &rootNote, &lowNote, &highNote }) s->slider.updateText();
    if (zone && zone->sample)
    {
        auto& S = *zone->sample;
        juce::String info = juce::String (S.name) + "  " + juce::String (S.length() / S.sampleRate, 2) + " s, "
                          + juce::String (S.sampleRate / 1000.0, 1) + " kHz, " + (S.isStereo() ? "stereo" : "mono");
        if (S.loopStart >= 0) info << ", loop points";
        sampleInfo.setText (info, juce::dontSendNotification);
        int xf = in.loopMode == ps::LoopMode::Crossfaded ? std::min ((int) (in.crossfadeMs * 0.001 * S.sampleRate), S.length() / 2) : 0;
        sampleView.setSample (zone->sample, xf, in.loopMode == ps::LoopMode::Natural);
    }
    else
    {
        sampleInfo.setText (in.type == IT::Sampler ? "Load a sample (WAV, AIFF, FLAC, OGG; up to 60 s)"
                                                   : "Add samples: note names in file names (e.g. Piano C3.wav) set their pitch",
                            juce::dontSendNotification);
        sampleView.setSample (nullptr, 0, false);
    }
    removeBtn.setEnabled (zone != nullptr); replaceBtn.setEnabled (zone != nullptr);
    updating = false;
    layout (true);
    repaint();
}

int InstrumentPanel::getIdealHeight() { return layout (false); }
void InstrumentPanel::resized() { layout (true); }

void InstrumentPanel::paint (juce::Graphics&) {}

int InstrumentPanel::layout (bool apply)
{
    const IT t = doc.instrument.type;
    int y = 0;
    const int w = getWidth();
    juce::Array<juce::Component*> shown;
    auto place = [&] (juce::Component& c, int h, int x = 0, int cw = -1)
    {
        if (apply) c.setBounds (x, y, cw < 0 ? w - x : cw, h);
        shown.add (&c);
    };
    auto row = [&] (juce::Component& c, int h = 24) { place (c, h); y += h; };
    auto gap = [&] (int g = 4) { y += g; };

    row (typeBox, 22); gap();
    row (gain); row (attack); row (release); gap (6);

    if (t == IT::WaveSynth || t == IT::GrainSynth)
    {
        row (waveBox, 22); gap();
        row (waveEditor, 70); gap (2);
        const int bw = w / 5;
        int x = 0;
        for (auto* b : { &normBtn, &revBtn, &lpBtn, &hpBtn, &joinBtn }) { place (*b, 22, x + 1, bw - 2); x += bw; }
        y += 22; gap();
        if (t == IT::WaveSynth) row (phaseBox, 22);
        else
        {
            row (grainShapeBox, 22); gap (2);
            row (formant); row (bandwidth); row (sweepOct); row (sweepMs);
        }
    }
    else if (t == IT::MultiWave)
    {
        row (mwModeBox, 22); gap (2);
        row (modAmount);
        if (doc.instrument.mwMode == ps::MultiWaveMode::ABAttackCSustain) row (abAttack);
        for (int k = 0; k < 3; ++k)
        {
            gap (4);
            row (oscWave[k], 22);
            row (oscLevel[k]); row (oscRatio[k]); row (oscDetune[k]);
        }
    }
    else
    {
        const bool multi = t == IT::MultiSampler;
        if (multi)
        {
            const int bw = w / 4;
            int x = 0;
            for (auto* b : { &addBtn, &replaceBtn, &removeBtn, &autoBtn }) { place (*b, 22, x + 1, bw - 2); x += bw; }
            y += 22; gap();
            row (zoneList, 110); gap();
        }
        else { row (loadBtn, 22); gap(); }
        row (sampleInfo, 18);
        row (sampleView, 56); gap();
        row (rootNote);
        if (multi) { row (lowNote); row (highNote); }
        row (loopBox, 22);
        if (doc.instrument.loopMode == ps::LoopMode::Crossfaded) row (crossfade);
    }

    if (apply)
        for (auto* c : getChildren()) c->setVisible (shown.contains (c));
    return y + 4;
}
