#include "Document.h"

Document::Document()
{
    formats.registerBasicFormats();
}

ps::Rect Document::targetRect() const
{
    if (! selection.isEmpty()) return selection.clippedTo (canvas.width(), canvas.height());
    return { 0, 0, canvas.width(), canvas.height() };
}

ps::Layer* Document::activeLayerPtr()
{
    if (canvas.activeLayer < 0) return nullptr;
    return &canvas.layers[(size_t) canvas.activeLayer];
}

// ------------------------------------------------------------------ undo ----
void Document::pushUndo()
{
    undoStack.push_back ({ canvas, timeBase });
    // Keep memory bounded: about 400 MB of float data at most, and 30 steps.
    const size_t perStep = (size_t) canvas.width() * (size_t) canvas.height() * 4u * (canvas.layers.size() * 2u + 1u);
    const size_t maxSteps = std::max<size_t> (2, std::min<size_t> (30, (400u << 20) / std::max<size_t> (1, perStep)));
    while (undoStack.size() > maxSteps) undoStack.erase (undoStack.begin());
    redoStack.clear();
}

bool Document::undo()
{
    if (undoStack.empty()) return false;
    redoStack.push_back ({ canvas, timeBase });
    canvas = undoStack.back().canvas; timeBase = undoStack.back().tb;
    undoStack.pop_back();
    selection = selection.clippedTo (canvas.width(), canvas.height());
    changed();
    return true;
}

bool Document::redo()
{
    if (redoStack.empty()) return false;
    undoStack.push_back ({ canvas, timeBase });
    canvas = redoStack.back().canvas; timeBase = redoStack.back().tb;
    redoStack.pop_back();
    changed();
    return true;
}

std::shared_ptr<ps::Score> Document::buildScore() const
{
    std::vector<float> gains;
    if (ampMapEnabled) gains = ps::amplitudeMapGains (ampMapCurve, ampMapGain, canvas.height());
    return ps::Score::build (canvas, tuning, timeBase, std::make_shared<const ps::Instrument> (instrument),
                             ampMapEnabled ? &gains : nullptr);
}

// ------------------------------------------------------------ operations ----
void Document::applyProcess (ps::Process p)
{
    pushUndo();
    ps::ProcessContext ctx;
    ctx.tuning = &tuning;
    ctx.grid = &canvas.grid;
    ctx.gridX = std::max (1, timeBase.pixelsPerBeat / 4);
    ctx.canvasHeight = canvas.height();
    if (auto* L = activeLayerPtr())
    {
        ps::applyProcess (*L, targetRect(), p, ctx);
        if (! canvas.isStereo()) L->g = L->r;
    }
    else
    {
        // grid layer: run the process on a temporary layer wrapping the grid plane
        ps::Layer tmp; tmp.r = canvas.grid; tmp.g = canvas.grid;
        ctx.grid = nullptr;
        ps::applyProcess (tmp, targetRect(), p, ctx);
        canvas.grid = tmp.r;
    }
    changed();
}

void Document::drawDefaultGrid (bool clearFirst)
{
    auto& g = canvas.grid;
    if (clearFirst) g.clear();
    const int W = canvas.width(), H = canvas.height();
    for (int row = 0; row < H; ++row)
        if (tuning.isOctaveRow (row))
            for (int x = 0; x < W; ++x) g.at (x, canvas.rowToY (row)) = std::max (g.at (x, canvas.rowToY (row)), 0.3f);
    const int ppb = std::max (1, timeBase.pixelsPerBeat);
    const int ppm = ppb * std::max (1, timeBase.beatsPerMeasure);
    for (int x = 0; x < W; x += ppb)
    {
        float v = (x % ppm == 0) ? 0.45f : 0.2f;
        for (int y = 0; y < H; ++y) g.at (x, y) = std::max (g.at (x, y), v);
    }
}

void Document::drawOctavesGrid()
{
    pushUndo();
    canvas.grid.clear();
    for (int row = 0; row < canvas.height(); ++row)
        if (tuning.isOctaveRow (row))
            for (int x = 0; x < canvas.width(); ++x) canvas.grid.at (x, canvas.rowToY (row)) = 0.35f;
    changed();
}

void Document::echoToGrid (bool allOctaves)
{
    auto* L = activeLayerPtr();
    if (! L) return;
    pushUndo();
    auto& g = canvas.grid;
    const int W = canvas.width(), H = canvas.height();
    g.clear();
    for (int y = 0; y < H; ++y)
        for (int x = 0; x < W; ++x)
        {
            float v = std::max (L->r.at (x, y), L->g.at (x, y));
            if (v <= 0) continue;
            g.at (x, y) = std::max (g.at (x, y), v);
            if (allOctaves && tuning.isRegular())
            {
                const int n = tuning.stepsPerOctave();
                for (int k = -16; k <= 16; ++k)
                {
                    int yy = y + k * n;
                    if (k != 0 && yy >= 0 && yy < H) g.at (x, yy) = std::max (g.at (x, yy), v);
                }
            }
        }
    changed();
}

void Document::resizeCanvas (int w, int h, bool scale)
{
    pushUndo();
    canvas.resize (w, h, scale);
    selection = {};
    changed();
}

void Document::setStereo (bool s)
{
    pushUndo();
    canvas.setStereo (s);
    changed();
}

void Document::setWavetable (const std::vector<float>& cycle, int presetIndex)
{
    instrument.table = std::make_shared<ps::Wavetable> (cycle);
    instrument.wavePreset = presetIndex;
    changed();
}

// ------------------------------------------------------------- clipboard ----
void Document::copySelection()
{
    ps::Rect r = targetRect();
    clipboard.resize (r.width(), r.height());
    for (int y = 0; y < r.height(); ++y)
        for (int x = 0; x < r.width(); ++x)
        {
            if (auto* L = activeLayerPtr())
            {
                clipboard.r.at (x, y) = L->r.at (r.x0 + x, r.y0 + y);
                clipboard.g.at (x, y) = L->g.at (r.x0 + x, r.y0 + y);
            }
            else clipboard.r.at (x, y) = clipboard.g.at (x, y) = canvas.grid.at (r.x0 + x, r.y0 + y);
        }
}

void Document::cutSelection()
{
    copySelection();
    pushUndo();
    if (auto* L = activeLayerPtr()) ps::clearRect (*L, targetRect());
    else { auto r = targetRect(); for (int y = r.y0; y < r.y1; ++y) for (int x = r.x0; x < r.x1; ++x) canvas.grid.at (x, y) = 0; }
    changed();
}

void Document::paste (ps::TransferMode mode)
{
    if (! hasClipboard()) return;
    pushUndo();
    const int dx = selection.isEmpty() ? 0 : selection.x0;
    const int dy = selection.isEmpty() ? 0 : selection.y0;
    if (auto* L = activeLayerPtr())
    {
        ps::combine (*L, clipboard, dx, dy, mode);
        if (! canvas.isStereo()) L->g = L->r;
    }
    else
    {
        ps::Layer tmp; tmp.r = canvas.grid; tmp.g = canvas.grid;
        ps::combine (tmp, clipboard, dx, dy, mode);
        canvas.grid = tmp.r;
    }
    selection = { dx, dy, dx + clipboard.width(), dy + clipboard.height() };
    selection = selection.clippedTo (canvas.width(), canvas.height());
    changed();
}

// ----------------------------------------------------------------- files ----
static juce::String encodeFloats (const std::vector<float>& v)
{
    juce::MemoryBlock mb (v.data(), v.size() * sizeof (float));
    return mb.toBase64Encoding();
}

static bool decodeFloats (const juce::String& s, std::vector<float>& v, size_t expected)
{
    juce::MemoryBlock mb;
    if (! mb.fromBase64Encoding (s)) return false;
    if (mb.getSize() != expected * sizeof (float)) return false;
    v.resize (expected);
    std::memcpy (v.data(), mb.getData(), mb.getSize());
    return true;
}

std::unique_ptr<juce::XmlElement> Document::createXml() const
{
    auto rootPtr = std::make_unique<juce::XmlElement> ("PictosynthProject");
    auto& root = *rootPtr;
    root.setAttribute ("version", 1);
    root.setAttribute ("width", canvas.width());
    root.setAttribute ("height", canvas.height());
    root.setAttribute ("stereo", canvas.isStereo());
    root.setAttribute ("tuning", (int) tuning.getType());
    root.setAttribute ("masterHz", tuning.masterHz);
    root.setAttribute ("octaveOffset", tuning.octaveOffset);
    if (tuning.getType() == ps::TuningType::Custom)
        root.setAttribute ("scl", juce::String (ps::Tuning::toScl (tuning.getScale())));
    root.setAttribute ("spp", timeBase.spp);
    root.setAttribute ("pixelsPerBeat", timeBase.pixelsPerBeat);
    root.setAttribute ("beatsPerMeasure", timeBase.beatsPerMeasure);
    root.setAttribute ("phaseMode", (int) phaseMode);
    root.setAttribute ("rampMs", rampMs);
    root.setAttribute ("level", level);
    root.addChildElement (instrumentToXml (instrument).release());
    {
        auto* am = root.createNewChildElement ("AmplitudeMap");
        am->setAttribute ("enabled", ampMapEnabled);
        am->setAttribute ("gain", ampMapGain);
        am->setAttribute ("curve", encodeFloats (ampMapCurve));
    }
    root.setAttribute ("activeLayer", canvas.activeLayer);
    root.setAttribute ("comments", comments);
    for (auto& L : canvas.layers)
    {
        auto* e = root.createNewChildElement ("Layer");
        e->setAttribute ("name", juce::String (L.name));
        e->setAttribute ("visible", L.visible);
        e->setAttribute ("r", encodeFloats (L.r.d));
        e->setAttribute ("g", encodeFloats (L.g.d));
    }
    root.createNewChildElement ("Grid")->setAttribute ("data", encodeFloats (canvas.grid.d));

    return rootPtr;
}

bool Document::restoreFromXml (const juce::XmlElement& xmlRef, juce::String& error, bool undoable)
{
    const auto* xml = &xmlRef;
    if (! xml->hasTagName ("PictosynthProject")) { error = "Not a Pictosynth project"; return false; }
    const int w = xml->getIntAttribute ("width"), h = xml->getIntAttribute ("height");
    if (w < 1 || h < 1 || w > 65536 || h > 8192) { error = "Bad picture size"; return false; }
    ps::Canvas c (w, h, xml->getBoolAttribute ("stereo", true));
    c.layers.clear();
    const size_t n = (size_t) w * (size_t) h;
    for (auto* e : xml->getChildWithTagNameIterator ("Layer"))
    {
        ps::Layer L; L.resize (w, h);
        L.name = e->getStringAttribute ("name", "Layer").toStdString();
        L.visible = e->getBoolAttribute ("visible", true);
        if (! decodeFloats (e->getStringAttribute ("r"), L.r.d, n) || ! decodeFloats (e->getStringAttribute ("g"), L.g.d, n))
        { error = "Corrupt layer data"; return false; }
        c.layers.push_back (std::move (L));
    }
    if (c.layers.empty()) { error = "Project has no layers"; return false; }
    if (auto* g = xml->getChildByName ("Grid")) decodeFloats (g->getStringAttribute ("data"), c.grid.d, n);
    c.activeLayer = juce::jlimit (-1, (int) c.layers.size() - 1, xml->getIntAttribute ("activeLayer", 0));

    if (undoable) pushUndo(); else { undoStack.clear(); redoStack.clear(); }
    canvas = std::move (c);
    auto type = (ps::TuningType) juce::jlimit (0, (int) ps::TuningType::NumTypes - 1, xml->getIntAttribute ("tuning", 0));
    if (type == ps::TuningType::Custom)
    {
        ps::Scale s; std::string err;
        if (ps::Tuning::parseScl (xml->getStringAttribute ("scl").toStdString(), s, err)) tuning.setCustomScale (s);
        else tuning.setType (ps::TuningType::Semitones);
    }
    else tuning.setType (type);
    tuning.masterHz = xml->getDoubleAttribute ("masterHz", 220.0);
    tuning.octaveOffset = xml->getIntAttribute ("octaveOffset", -2);
    timeBase.spp = xml->getDoubleAttribute ("spp", timeBase.spp);
    timeBase.pixelsPerBeat = xml->getIntAttribute ("pixelsPerBeat", 32);
    timeBase.beatsPerMeasure = xml->getIntAttribute ("beatsPerMeasure", 4);
    phaseMode = (ps::PhaseMode) juce::jlimit (0, 4, xml->getIntAttribute ("phaseMode", 4));
    rampMs = (float) xml->getDoubleAttribute ("rampMs", 4.0);
    level = (float) xml->getDoubleAttribute ("level", 0.25);
    ampMapCurve.assign (64, 0.5f); ampMapGain = 1.0f; ampMapEnabled = true;
    if (auto* am = xml->getChildByName ("AmplitudeMap"))
    {
        ampMapEnabled = am->getBoolAttribute ("enabled", true);
        ampMapGain = (float) am->getDoubleAttribute ("gain", 1.0);
        std::vector<float> curve;
        if (decodeFloats (am->getStringAttribute ("curve"), curve, 64)) ampMapCurve = curve;
    }
    if (auto* ie = xml->getChildByName ("Instrument"))
        instrument = instrumentFromXml (*ie);
    else
    {
        // projects saved before instruments existed: a WaveSynth with the stored table
        instrument = ps::Instrument();
        instrument.wavePreset = xml->getIntAttribute ("wavePreset", 0);
        std::vector<float> cyc;
        juce::MemoryBlock mb;
        if (mb.fromBase64Encoding (xml->getStringAttribute ("wavetable")) && mb.getSize() >= sizeof (float) * 16)
        {
            cyc.resize (mb.getSize() / sizeof (float));
            std::memcpy (cyc.data(), mb.getData(), cyc.size() * sizeof (float));
            instrument.table = std::make_shared<ps::Wavetable> (cyc);
        }
    }
    comments = xml->getStringAttribute ("comments");
    selection = {};
    changed();
    return true;
}

// ------------------------------------------------------- instrument xml ----
static void tableToXml (juce::XmlElement& e, const char* prefix, const std::shared_ptr<const ps::Wavetable>& t, int preset)
{
    e.setAttribute (juce::String (prefix) + "Preset", preset);
    if (preset < 0 && t) e.setAttribute (juce::String (prefix) + "Cycle", encodeFloats (t->cycle()));
}

static std::shared_ptr<const ps::Wavetable> tableFromXml (const juce::XmlElement& e, const char* prefix, int& preset)
{
    preset = e.getIntAttribute (juce::String (prefix) + "Preset", 0);
    if (preset >= 0 && preset < (int) ps::Wavetable::Preset::NumPresets)
        return std::make_shared<ps::Wavetable> (ps::Wavetable::preset ((ps::Wavetable::Preset) preset));
    juce::MemoryBlock mb;
    if (mb.fromBase64Encoding (e.getStringAttribute (juce::String (prefix) + "Cycle")) && mb.getSize() >= 16 * sizeof (float))
    {
        std::vector<float> c (mb.getSize() / sizeof (float));
        std::memcpy (c.data(), mb.getData(), c.size() * sizeof (float));
        return std::make_shared<ps::Wavetable> (c);
    }
    preset = 0;
    return std::make_shared<ps::Wavetable>();
}

std::unique_ptr<juce::XmlElement> Document::instrumentToXml (const ps::Instrument& in)
{
    auto e = std::make_unique<juce::XmlElement> ("Instrument");
    e->setAttribute ("type", (int) in.type);
    e->setAttribute ("gain", in.gain);
    e->setAttribute ("attackMs", in.attackMs);
    e->setAttribute ("releaseMs", in.releaseMs);
    tableToXml (*e, "wave", in.table, in.wavePreset);
    e->setAttribute ("grainShape", (int) in.grainShape);
    e->setAttribute ("formant", in.formant);
    e->setAttribute ("bandwidth", in.bandwidth);
    e->setAttribute ("sweepOctaves", in.sweepOctaves);
    e->setAttribute ("sweepMs", in.sweepMs);
    e->setAttribute ("mwMode", (int) in.mwMode);
    e->setAttribute ("modAmount", in.modAmount);
    e->setAttribute ("abAttackMs", in.abAttackMs);
    for (auto& o : in.osc)
    {
        auto* oe = e->createNewChildElement ("Osc");
        tableToXml (*oe, "wave", o.table, o.wavePreset);
        oe->setAttribute ("level", o.level);
        oe->setAttribute ("ratio", o.ratio);
        oe->setAttribute ("detune", o.detuneCents);
    }
    e->setAttribute ("loopMode", (int) in.loopMode);
    e->setAttribute ("crossfadeMs", in.crossfadeMs);
    for (auto& z : in.zones)
    {
        if (! z.sample) continue;
        auto* ze = e->createNewChildElement ("Zone");
        ze->setAttribute ("root", z.rootNote);
        ze->setAttribute ("low", z.lowNote);
        ze->setAttribute ("high", z.highNote);
        ze->setAttribute ("name", juce::String (z.sample->name));
        ze->setAttribute ("sampleRate", z.sample->sampleRate);
        ze->setAttribute ("loopStart", z.sample->loopStart);
        ze->setAttribute ("loopEnd", z.sample->loopEnd);
        ze->setAttribute ("left", encodeFloats (z.sample->left));
        if (z.sample->isStereo()) ze->setAttribute ("right", encodeFloats (z.sample->right));
    }
    return e;
}

ps::Instrument Document::instrumentFromXml (const juce::XmlElement& e)
{
    ps::Instrument in;
    in.type = (ps::InstrumentType) juce::jlimit (0, (int) ps::InstrumentType::NumTypes - 1, e.getIntAttribute ("type"));
    in.gain = (float) e.getDoubleAttribute ("gain", 1.0);
    in.attackMs = (float) e.getDoubleAttribute ("attackMs", 0.0);
    in.releaseMs = (float) e.getDoubleAttribute ("releaseMs", 0.0);
    in.table = tableFromXml (e, "wave", in.wavePreset);
    in.grainShape = (ps::GrainShape) juce::jlimit (0, (int) ps::GrainShape::NumShapes - 1, e.getIntAttribute ("grainShape"));
    in.formant = (float) e.getDoubleAttribute ("formant", 2.0);
    in.bandwidth = (float) e.getDoubleAttribute ("bandwidth", 0.5);
    in.sweepOctaves = (float) e.getDoubleAttribute ("sweepOctaves", 0.0);
    in.sweepMs = (float) e.getDoubleAttribute ("sweepMs", 200.0);
    in.mwMode = (ps::MultiWaveMode) juce::jlimit (0, (int) ps::MultiWaveMode::NumModes - 1, e.getIntAttribute ("mwMode"));
    in.modAmount = (float) e.getDoubleAttribute ("modAmount", 0.3);
    in.abAttackMs = (float) e.getDoubleAttribute ("abAttackMs", 150.0);
    int k = 0;
    for (auto* oe : e.getChildWithTagNameIterator ("Osc"))
    {
        if (k >= 3) break;
        auto& o = in.osc[(size_t) k++];
        o.table = tableFromXml (*oe, "wave", o.wavePreset);
        o.level = (float) oe->getDoubleAttribute ("level", 1.0);
        o.ratio = (float) oe->getDoubleAttribute ("ratio", 1.0);
        o.detuneCents = (float) oe->getDoubleAttribute ("detune", 0.0);
    }
    in.loopMode = (ps::LoopMode) juce::jlimit (0, (int) ps::LoopMode::NumModes - 1, e.getIntAttribute ("loopMode"));
    in.crossfadeMs = (float) e.getDoubleAttribute ("crossfadeMs", 50.0);
    for (auto* ze : e.getChildWithTagNameIterator ("Zone"))
    {
        if ((int) in.zones.size() >= ps::Instrument::maxZones) break;
        auto d = std::make_shared<ps::SampleData>();
        d->name = ze->getStringAttribute ("name").toStdString();
        d->sampleRate = ze->getDoubleAttribute ("sampleRate", 44100.0);
        d->loopStart = ze->getIntAttribute ("loopStart", -1);
        d->loopEnd = ze->getIntAttribute ("loopEnd", -1);
        juce::MemoryBlock mb;
        if (! mb.fromBase64Encoding (ze->getStringAttribute ("left")) || mb.getSize() < sizeof (float)) continue;
        d->left.resize (mb.getSize() / sizeof (float));
        std::memcpy (d->left.data(), mb.getData(), d->left.size() * sizeof (float));
        if (ze->hasAttribute ("right") && decodeFloats (ze->getStringAttribute ("right"), d->right, d->left.size())) {}
        else d->right.clear();
        ps::SampleZone z;
        z.sample = d;
        z.rootNote = juce::jlimit (0, 127, ze->getIntAttribute ("root", 60));
        z.lowNote = juce::jlimit (0, 127, ze->getIntAttribute ("low", 0));
        z.highNote = juce::jlimit (0, 127, ze->getIntAttribute ("high", 127));
        in.zones.push_back (z);
    }
    return in;
}

// --------------------------------------------------------------- samples ----
std::shared_ptr<ps::SampleData> Document::readSample (const juce::File& f, juce::String& error)
{
    std::unique_ptr<juce::AudioFormatReader> reader (formats.createReaderFor (f));
    if (! reader) { error = "Unsupported or unreadable sound file: " + f.getFileName(); return nullptr; }
    const auto maxLen = (juce::int64) (reader->sampleRate * 60.0);
    if (reader->lengthInSamples <= 1) { error = f.getFileName() + " is empty"; return nullptr; }
    const int len = (int) juce::jmin (reader->lengthInSamples, maxLen);
    juce::AudioBuffer<float> buf ((int) juce::jmin (2u, reader->numChannels), len);
    reader->read (&buf, 0, len, 0, true, true);
    auto d = std::make_shared<ps::SampleData>();
    d->name = f.getFileName().toStdString();
    d->sampleRate = reader->sampleRate;
    d->left.assign (buf.getReadPointer (0), buf.getReadPointer (0) + len);
    if (buf.getNumChannels() > 1) d->right.assign (buf.getReadPointer (1), buf.getReadPointer (1) + len);
    // embedded loop points (WAV 'smpl' / AIFF markers) for the Natural loop mode
    auto& md = reader->metadataValues;
    if (md.getValue ("NumSampleLoops", "0").getIntValue() > 0 || md.containsKey ("Loop0Start"))
    {
        int ls = md.getValue ("Loop0Start", "-1").getIntValue(), le = md.getValue ("Loop0End", "-1").getIntValue();
        if (ls >= 0 && le > ls && le <= len) { d->loopStart = ls; d->loopEnd = le + 1 <= len ? le + 1 : le; }
    }
    return d;
}

bool Document::loadSample (const juce::File& f, int zoneIndex, juce::String& error)
{
    auto d = readSample (f, error);
    if (! d) return false;
    pushUndo();
    ps::SampleZone z;
    z.sample = d;
    int named = ps::Instrument::noteFromName (d->name);
    z.rootNote = named >= 0 ? named : 60;
    if (zoneIndex >= 0 && zoneIndex < (int) instrument.zones.size())
    {
        z.lowNote = instrument.zones[(size_t) zoneIndex].lowNote;
        z.highNote = instrument.zones[(size_t) zoneIndex].highNote;
        if (named < 0) z.rootNote = instrument.zones[(size_t) zoneIndex].rootNote;
        instrument.zones[(size_t) zoneIndex] = z;
    }
    else if ((int) instrument.zones.size() < ps::Instrument::maxZones)
        instrument.zones.push_back (z);
    else { error = "A MultiSampler holds at most 32 samples"; return false; }
    changed();
    return true;
}

int Document::addSamples (const juce::Array<juce::File>& files, juce::String& error)
{
    std::vector<ps::SampleZone> added;
    bool allNamed = true;
    for (auto& f : files)
    {
        if ((int) (instrument.zones.size() + added.size()) >= ps::Instrument::maxZones) { error = "Only the first 32 samples were used"; break; }
        juce::String e;
        auto d = readSample (f, e);
        if (! d) { error = e; continue; }
        ps::SampleZone z; z.sample = d;
        z.rootNote = ps::Instrument::noteFromName (d->name);
        allNamed &= z.rootNote >= 0;
        added.push_back (z);
    }
    if (added.empty()) return 0;
    pushUndo();
    if (! allNamed)
    {
        // no note names: spread the files over 7 octaves in file order (from C1 = 36)
        const int n = (int) added.size();
        for (int i = 0; i < n; ++i)
            if (added[(size_t) i].rootNote < 0) added[(size_t) i].rootNote = 36 + (int) std::lround ((i + 0.5) * 84.0 / n);
    }
    for (auto& z : added) instrument.zones.push_back (z);
    instrument.autoRanges();
    changed();
    return (int) added.size();
}

bool Document::saveProject (const juce::File& f, juce::String& error)
{
    auto root = createXml();
    juce::FileOutputStream out (f);
    if (! out.openedOk()) { error = "Cannot write " + f.getFullPathName(); return false; }
    out.setPosition (0); out.truncate();
    {
        juce::GZIPCompressorOutputStream gz (out, 6);
        gz << root->toString();
    }
    file = f;
    return true;
}

bool Document::loadProject (const juce::File& f, juce::String& error)
{
    juce::FileInputStream in (f);
    if (! in.openedOk()) { error = "Cannot open " + f.getFullPathName(); return false; }
    juce::GZIPDecompressorInputStream gz (in);
    auto xml = juce::parseXML (gz.readEntireStreamAsString());
    if (! xml) { error = "Not a Pictosynth project"; return false; }
    if (! restoreFromXml (*xml, error, true)) return false;
    file = f;
    changed();
    return true;
}

bool Document::importImage (const juce::File& f, juce::String& error)
{
    auto img = juce::ImageFileFormat::loadFrom (f);
    if (! img.isValid()) { error = "Cannot read image " + f.getFileName(); return false; }
    // Rescaled to the picture size, as in the original Image Synth.
    img = img.rescaled (canvas.width(), canvas.height(), juce::Graphics::highResamplingQuality);
    auto* L = activeLayerPtr();
    if (! L) { error = "Select an image layer (not the grid) first"; return false; }
    pushUndo();
    juce::Image::BitmapData bd (img, juce::Image::BitmapData::readOnly);
    for (int y = 0; y < canvas.height(); ++y)
        for (int x = 0; x < canvas.width(); ++x)
        {
            auto c = bd.getPixelColour (x, y);
            float r = c.getFloatRed(), g = c.getFloatGreen(), b = c.getFloatBlue();
            if (canvas.isStereo()) { L->r.at (x, y) = r; L->g.at (x, y) = g; }
            else { float lum = 0.299f * r + 0.587f * g + 0.114f * b; L->r.at (x, y) = L->g.at (x, y) = lum; }
            canvas.grid.at (x, y) = canvas.isStereo() ? b : canvas.grid.at (x, y);
        }
    changed();
    return true;
}

bool Document::exportImage (const juce::File& f, juce::String& error) const
{
    ps::Plane r, g;
    canvas.compositeImage (r, g);
    juce::Image img (juce::Image::RGB, canvas.width(), canvas.height(), true);
    for (int y = 0; y < canvas.height(); ++y)
        for (int x = 0; x < canvas.width(); ++x)
            img.setPixelAt (x, y, juce::Colour::fromFloatRGBA (r.at (x, y), g.at (x, y), canvas.grid.at (x, y), 1.0f));
    f.deleteFile();
    juce::FileOutputStream out (f);
    if (! out.openedOk()) { error = "Cannot write " + f.getFullPathName(); return false; }
    juce::PNGImageFormat png;
    if (! png.writeImageToStream (img, out)) { error = "PNG encoding failed"; return false; }
    return true;
}

bool Document::analyzeSoundFile (const juce::File& f, bool toGrid, juce::String& error)
{
    std::unique_ptr<juce::AudioFormatReader> reader (formats.createReaderFor (f));
    if (! reader) { error = "Unsupported or unreadable sound file"; return false; }
    const auto len = reader->lengthInSamples;
    if (len <= 0 || len > (juce::int64) 48000 * 60 * 30) { error = "Sound is empty or longer than 30 minutes"; return false; }
    juce::AudioBuffer<float> buf ((int) juce::jmin (2u, reader->numChannels), (int) len);
    reader->read (&buf, 0, (int) len, 0, true, true);
    if (! toGrid && ! activeLayerPtr()) { error = "Select an image layer (not the grid) first"; return false; }
    pushUndo();
    ps::AnalyzeSettings st;
    st.toGrid = toGrid;
    st.fitDurationToCanvas = ! toGrid;
    // Larger FFT for low tunings with fine steps, smaller for fast pictures.
    st.fftSize = reader->sampleRate > 50000 ? 16384 : 8192;
    const float* l = buf.getReadPointer (0);
    const float* r = buf.getNumChannels() > 1 ? buf.getReadPointer (1) : l;
    ps::analyzeToCanvas (l, r, buf.getNumSamples(), reader->sampleRate, tuning, timeBase, canvas, st);
    changed();
    return true;
}

bool Document::renderToFile (const juce::File& f, bool normalise, int loops, juce::String& error, double sampleRate)
{
    std::vector<float> L, R;
    auto score = buildScore();
    auto sel = selection;
    int start = sel.isEmpty() ? 0 : sel.x0, end = sel.isEmpty() ? -1 : sel.x1;
    ps::renderScore (score, sampleRate, phaseMode, level, rampMs, L, R, start, end, loops);
    if (L.empty()) { error = "Nothing to render"; return false; }
    float peak = 0;
    for (size_t i = 0; i < L.size(); ++i) peak = std::max (peak, std::max (std::fabs (L[i]), std::fabs (R[i])));
    if (normalise || peak > 1.0f) ps::normaliseTo (L, R, 0.97f);   // overflow handler

    const bool mono = ! canvas.isStereo();
    juce::AudioBuffer<float> buf (mono ? 1 : 2, (int) L.size());
    std::memcpy (buf.getWritePointer (0), L.data(), L.size() * sizeof (float));
    if (! mono) std::memcpy (buf.getWritePointer (1), R.data(), R.size() * sizeof (float));

    f.deleteFile();
    std::unique_ptr<juce::OutputStream> os = std::make_unique<juce::FileOutputStream> (f);
    if (! static_cast<juce::FileOutputStream*> (os.get())->openedOk()) { error = "Cannot write " + f.getFullPathName(); return false; }
    std::unique_ptr<juce::AudioFormat> fmt;
    if (f.hasFileExtension ("aif;aiff")) fmt = std::make_unique<juce::AiffAudioFormat>();
    else fmt = std::make_unique<juce::WavAudioFormat>();
    auto opts = juce::AudioFormatWriterOptions().withSampleRate (sampleRate)
                                                .withNumChannels (buf.getNumChannels())
                                                .withBitsPerSample (24);
    auto w = fmt->createWriterFor (os, opts);
    if (! w) { error = "Cannot create audio writer"; return false; }
    w->writeFromAudioSampleBuffer (buf, 0, buf.getNumSamples());
    return true;
}

bool Document::loadScl (const juce::File& f, juce::String& error)
{
    ps::Scale s; std::string err;
    if (! ps::Tuning::parseScl (f.loadFileAsString().toStdString(), s, err)) { error = err; return false; }
    tuning.setCustomScale (s);
    changed();
    return true;
}

bool Document::saveScl (const juce::File& f, juce::String& error) const
{
    if (! f.replaceWithText (ps::Tuning::toScl (tuning.getScale()))) { error = "Cannot write file"; return false; }
    return true;
}

void Document::loadDemo()
{
    pushUndo();
    canvas = ps::Canvas (512, 96, true);
    tuning.setType (ps::TuningType::Semitones);
    tuning.masterHz = 220.0; tuning.octaveOffset = -2;
    timeBase = ps::TimeBase();
    timeBase.setBpm (100);
    setWavetable (ps::Wavetable::preset (ps::Wavetable::Preset::Hollow), (int) ps::Wavetable::Preset::Hollow);
    auto& L = canvas.layers[0];
    auto& c = canvas;
    auto setPx = [&] (int x, int row, float l, float r)
    {
        if (x < 0 || x >= c.width() || row < 0 || row >= c.height()) return;
        int y = c.rowToY (row);
        L.r.at (x, y) = std::max (L.r.at (x, y), l);
        L.g.at (x, y) = std::max (L.g.at (x, y), r);
    };
    // Chord progression Am - F - C - G (rows: semitones above A0 = 55 Hz)
    const int roots[] = { 12, 8, 15, 10 };            // A1, F1, C2, G1
    const int chord[4][3] = { { 24, 27, 31 }, { 20, 24, 27 }, { 27, 31, 34 }, { 22, 26, 29 } };
    for (int bar = 0; bar < 4; ++bar)
    {
        const int x0 = bar * 128;
        for (int i = 0; i < 128; ++i)
        {
            float env = std::exp (-i / 90.0f);
            setPx (x0 + i, roots[bar], 0.8f * env, 0.8f * env);                 // bass, centre
            setPx (x0 + i, roots[bar] + 12, 0.25f * env, 0.25f * env);
            for (int k = 0; k < 3; ++k)
            {
                float pad = 0.22f * (i < 16 ? i / 16.0f : 1.0f) * (i > 112 ? (128 - i) / 16.0f : 1.0f);
                setPx (x0 + i, chord[bar][k], k == 0 ? pad : pad * 0.6f, k == 2 ? pad : pad * 0.6f);
            }
        }
        // Arpeggio in 8th notes, alternating left/right
        for (int n = 0; n < 8; ++n)
        {
            int row = chord[bar][n % 3] + 12 * (n / 3 % 2 + 1);
            for (int i = 0; i < 14; ++i)
            {
                float env = std::exp (-i / 5.0f);
                bool left = n % 2 == 0;
                setPx (x0 + n * 16 + i, row, left ? env : env * 0.3f, left ? env * 0.3f : env);
                setPx (x0 + n * 16 + i, row + 12, (left ? env : env * 0.3f) * 0.3f, (left ? env * 0.3f : env) * 0.3f);
            }
        }
    }
    // A rising glissando shimmer across the last bar
    for (int i = 0; i < 128; ++i)
    {
        int row = 60 + i / 6;
        float a = 0.15f * std::sin (juce::MathConstants<float>::pi * i / 128.0f);
        setPx (384 + i, row, a, a * 0.5f);
    }
    selection = {};
    file = juce::File();
    level = 0.25f;
    rampMs = 4.0f;
    changed();
}

void Document::applyDisplacement (const ps::Plane& map, float ax, float ay, bool aa)
{
    pushUndo();
    if (auto* L = activeLayerPtr())
    {
        ps::displace (*L, targetRect(), map, ax, ay, aa);
        if (! canvas.isStereo()) L->g = L->r;
    }
    else
        ps::displacePlane (canvas.grid, targetRect(), map, ax, ay, aa);
    changed();
}

void Document::makePassThroughFilter (int w, int h)
{
    canvas = ps::Canvas (w, h, true);
    for (auto& v : canvas.layers[0].r.d) v = 0.5f;
    for (auto& v : canvas.layers[0].g.d) v = 0.5f;
    tuning = ps::Tuning();
    selection = {};
    file = juce::File();
}

void Document::loadDemoFilter()
{
    pushUndo();
    makePassThroughFilter (512, 108);
    auto& L = canvas.layers[0];
    const int W = canvas.width(), H = canvas.height();
    for (int x = 0; x < W; ++x)
    {
        // a band sweeping up and down across 6 octaves, left channel ahead of the right
        auto centre = [&] (double phase) { return 18.0 + 72.0 * (0.5 - 0.5 * std::cos (2.0 * juce::MathConstants<double>::pi * (x / (double) W * 2.0 + phase))); };
        const double cl = centre (0.0), cr = centre (0.08);
        for (int row = 0; row < H; ++row)
        {
            const int y = canvas.rowToY (row);
            auto band = [&] (double c) { double d = (row - c) / 3.0; return (float) (0.22 + 0.78 * std::exp (-d * d)); };   // floor ~ -19 dB, peak +12 dB
            L.r.at (x, y) = band (cl);
            L.g.at (x, y) = band (cr);
        }
    }
    changed();
}
