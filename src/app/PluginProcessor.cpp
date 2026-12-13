#include "PluginProcessor.h"
#include "PluginEditor.h"

juce::AudioProcessorValueTreeState::ParameterLayout PictosynthProcessor::createLayout (bool standalone)
{
    using namespace juce;
    AudioProcessorValueTreeState::ParameterLayout l;
    l.add (std::make_unique<AudioParameterChoice> (ParameterID { "mode", 1 }, "Playback Mode",
                                                   StringArray { "Free (Play button)", "Host sync", "MIDI notes" },
                                                   standalone ? 0 : 2));
    l.add (std::make_unique<AudioParameterFloat> (ParameterID { "level", 1 }, "Level",
                                                  NormalisableRange<float> (0.0f, 1.0f, 0.001f, 0.5f), 0.25f));
    l.add (std::make_unique<AudioParameterFloat> (ParameterID { "declick", 1 }, "Declick",
                                                  NormalisableRange<float> (0.1f, 50.0f, 0.01f, 0.4f), 4.0f,
                                                  AudioParameterFloatAttributes().withLabel ("ms")));
    l.add (std::make_unique<AudioParameterFloat> (ParameterID { "release", 1 }, "Note Release",
                                                  NormalisableRange<float> (1.0f, 4000.0f, 0.1f, 0.3f), 40.0f,
                                                  AudioParameterFloatAttributes().withLabel ("ms")));
    l.add (std::make_unique<AudioParameterInt> (ParameterID { "transpose", 1 }, "Transpose", -48, 48, 0,
                                                AudioParameterIntAttributes().withLabel ("st")));
    l.add (std::make_unique<AudioParameterInt> (ParameterID { "root", 1 }, "Root Note", 0, 127, 60,
                                                AudioParameterIntAttributes().withStringFromValueFunction (
                                                    [] (int v, int) { return MidiMessage::getMidiNoteName (v, true, true, 3); })));
    l.add (std::make_unique<AudioParameterBool> (ParameterID { "loop", 1 }, "Loop", ! standalone));
    l.add (std::make_unique<AudioParameterFloat> (ParameterID { "output", 1 }, "Output",
                                                  NormalisableRange<float> (0.0f, 2.0f, 0.001f), 1.0f));
    l.add (std::make_unique<AudioParameterInt> (ParameterID { "voices", 1 }, "Voices", 1, maxVoices, 4));
    return l;
}

PictosynthProcessor::PictosynthProcessor()
    : AudioProcessor (BusesProperties().withOutput ("Output", juce::AudioChannelSet::stereo(), true)),
      params (*this, nullptr, "PARAMS", createLayout (wrapperType == wrapperType_Standalone))
{
    pMode = params.getRawParameterValue ("mode");
    pLevel = params.getRawParameterValue ("level");
    pDeclick = params.getRawParameterValue ("declick");
    pRelease = params.getRawParameterValue ("release");
    pTranspose = params.getRawParameterValue ("transpose");
    pRoot = params.getRawParameterValue ("root");
    pLoop = params.getRawParameterValue ("loop");
    pOutput = params.getRawParameterValue ("output");
    pVoices = params.getRawParameterValue ("voices");
    doc.loadDemo();          // a fresh instance opens with the demo picture, so it makes sound straight away
    doc.clearHistory();
    doc.addChangeListener (this);
    filterDoc.makePassThroughFilter (512, 108);
    filterDoc.clearHistory();
    filterDoc.addChangeListener (this);
    updateFilterPicture();
    updateScore();
    updateSynthSettings();
}

PictosynthProcessor::~PictosynthProcessor()
{
    doc.removeChangeListener (this);
    filterDoc.removeChangeListener (this);
}

bool PictosynthProcessor::isBusesLayoutSupported (const BusesLayout& layouts) const
{
    const auto out = layouts.getMainOutputChannelSet();
    return out == juce::AudioChannelSet::stereo() || out == juce::AudioChannelSet::mono();
}

PictosynthProcessor::Mode PictosynthProcessor::getMode() const
{
    return (Mode) juce::jlimit (0, 2, (int) pMode->load());
}

// ------------------------------------------------------- message thread ----
void PictosynthProcessor::changeListenerCallback (juce::ChangeBroadcaster* source)
{
    if (source == &filterDoc) { updateFilterPicture(); return; }
    updateScore();
    updateSynthSettings();
    auto s = doc.selection;
    setPlayRange (s.isEmpty() ? 0 : s.x0, s.isEmpty() ? -1 : s.x1);
}

void PictosynthProcessor::updateScore()
{
    auto s = std::shared_ptr<const ps::Score> (doc.buildScore());
    keepAlive.push_back (s);                         // freed here, never on the audio thread
    while (keepAlive.size() > 4) keepAlive.pop_front();
    std::lock_guard<std::mutex> lk (handover);
    pendingScore = std::move (s);
    hasPendingScore = true;
}

void PictosynthProcessor::updateSynthSettings()
{
    std::lock_guard<std::mutex> lk (handover);
    pendingPhase = doc.phaseMode;
    pendingPhaseValid = true;
}

void PictosynthProcessor::setPlayRange (int start, int end)
{
    std::lock_guard<std::mutex> lk (handover);
    pendingStart = start; pendingEnd = end; pendingRangeValid = true;
}

void PictosynthProcessor::play (double from)
{
    std::lock_guard<std::mutex> lk (handover);
    pendingTransport = { true, true, from };
    sounding = true;
    position = from;
}

void PictosynthProcessor::stop()
{
    std::lock_guard<std::mutex> lk (handover);
    pendingTransport = { true, false, 0 };
}

void PictosynthProcessor::syncDocFromParams()
{
    doc.level = pLevel->load();
    doc.rampMs = pDeclick->load();
}

void PictosynthProcessor::syncParamsFromDoc()
{
    auto set = [this] (const char* id, float v)
    {
        if (auto* p = params.getParameter (id)) p->setValueNotifyingHost (p->convertTo0to1 (v));
    };
    set ("level", doc.level);
    set ("declick", doc.rampMs);
}

// --------------------------------------------------------- audio thread ----
void PictosynthProcessor::prepareToPlay (double sampleRate, int samplesPerBlock)
{
    std::lock_guard<std::mutex> lk (handover);
    currentSampleRate = sampleRate;
    const size_t n = (size_t) std::max (samplesPerBlock, 512) * 2;
    tmpL.assign (n, 0.0f); tmpR.assign (n, 0.0f); mixL.assign (n, 0.0f); mixR.assign (n, 0.0f);
    transport.prepare (sampleRate);
    for (auto& v : voices) { v.synth.prepare (sampleRate); v.active = false; }
    transportPlaying = false;
    hostWasPlaying = false;
}

void PictosynthProcessor::renderSegment (float* L, float* R, int n, double pitchBase, float level, float declick, bool loop)
{
    std::fill (L, L + n, 0.0f);
    std::fill (R, R + n, 0.0f);
    auto addFrom = [&] (ps::ImageSynth& s)
    {
        s.process (tmpL.data(), tmpR.data(), n);
        for (int i = 0; i < n; ++i) { L[i] += tmpL[(size_t) i]; R[i] += tmpR[(size_t) i]; }
    };
    if (transportPlaying)
    {
        transport.gain = level; transport.rampMs = declick; transport.pitchRatio = pitchBase;
        addFrom (transport);
        if (transport.isFinished()) transportPlaying = false;
    }
    const int root = (int) pRoot->load();
    for (auto& v : voices)
    {
        if (! v.active) continue;
        v.synth.gain = level * v.velocity;
        v.synth.rampMs = declick;
        v.synth.pitchRatio = pitchBase * std::pow (2.0, (v.note - root) / 12.0);
        if (! v.synth.isReleasing()) v.synth.setRange (rangeStart, rangeEnd, loop);
        addFrom (v.synth);
        if (v.synth.isFinished()) v.active = false;
    }
}

void PictosynthProcessor::handleMidi (const juce::MidiMessage& m, double, float, float, float releaseMs, bool loop)
{
    const int nVoices = juce::jlimit (1, maxVoices, (int) pVoices->load());
    if (m.isNoteOn())
    {
        Voice* target = nullptr;
        for (int i = 0; i < nVoices; ++i) if (! voices[(size_t) i].active) { target = &voices[(size_t) i]; break; }
        if (! target)   // steal the oldest voice
        {
            target = &voices[0];
            for (int i = 1; i < nVoices; ++i) if (voices[(size_t) i].order < target->order) target = &voices[(size_t) i];
        }
        target->note = m.getNoteNumber();
        target->velocity = m.getFloatVelocity();
        target->order = ++voiceCounter;
        target->active = true;
        target->synth.sppOverride = 0;
        target->synth.setRange (rangeStart, rangeEnd, loop);
        target->synth.setPositionColumns (rangeStart);
    }
    else if (m.isNoteOff())
    {
        for (auto& v : voices)
            if (v.active && v.note == m.getNoteNumber() && ! v.synth.isReleasing()) v.synth.release (releaseMs);
    }
    else if (m.isAllNotesOff() || m.isAllSoundOff())
    {
        for (auto& v : voices) if (v.active) v.synth.release (m.isAllSoundOff() ? 5.0f : releaseMs);
    }
}

void PictosynthProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi)
{
    juce::ScopedNoDenormals noDenormals;
    const int n = buffer.getNumSamples();
    buffer.clear();

    const Mode mode = getMode();
    const float level = pLevel->load(), declick = pDeclick->load(), releaseMs = pRelease->load();
    const bool loop = pLoop->load() > 0.5f;
    const double pitchBase = std::pow (2.0, (double) (int) pTranspose->load() / 12.0);

    {
        std::unique_lock<std::mutex> lk (handover, std::try_to_lock);
        if (lk.owns_lock())
        {
            if (hasPendingScore)
            {
                transport.setScore (pendingScore);
                for (auto& v : voices) v.synth.setScore (pendingScore);
                pendingScore.reset();
                hasPendingScore = false;
            }
            if (pendingPhaseValid)
            {
                if (transport.phaseMode != pendingPhase)
                {
                    transport.phaseMode = pendingPhase; transport.resetPhases();
                    for (auto& v : voices) { v.synth.phaseMode = pendingPhase; v.synth.resetPhases(); }
                }
                pendingPhaseValid = false;
            }
            if (hasPendingFilterSource)
            {
                audioFilterSource = pendingFilterSource;
                pendingFilterSource.reset();
                hasPendingFilterSource = false;
                if (audioFilterSource)
                    filterEngine.setSource (audioFilterSource->left.data(),
                                            audioFilterSource->right.empty() ? nullptr : audioFilterSource->right.data(),
                                            audioFilterSource->length(), audioFilterSource->sampleRate);
                else filterEngine.setSource (nullptr, nullptr, 0, 44100.0);
                filterPlaying = false;
            }
            if (hasPendingFilterPicture)
            {
                filterEngine.setPicture (pendingFilterPicture);
                pendingFilterPicture.reset();
                hasPendingFilterPicture = false;
            }
            if (pendingFilterTransport.valid)
            {
                if (pendingFilterTransport.play && audioFilterSource)
                {
                    filterEngine.seek (pendingFilterTransport.fromSample);
                    resampleFrac = 1.0; rsL0 = rsR0 = rsL1 = rsR1 = 0;
                    filterPlaying = true;
                }
                else filterPlaying = false;
                pendingFilterTransport.valid = false;
            }
            if (pendingRangeValid)
            {
                rangeStart = pendingStart; rangeEnd = pendingEnd; pendingRangeValid = false;
                if (transportPlaying) transport.setRange (rangeStart, rangeEnd, loop);
            }
            if (pendingTransport.valid)
            {
                if (pendingTransport.play)
                {
                    transport.sppOverride = 0;
                    transport.setRange (rangeStart, rangeEnd, loop);
                    transport.setPositionColumns (pendingTransport.from);
                    transportPlaying = true;
                }
                else if (transportPlaying) transport.release (std::max (declick, 10.0f));
                pendingTransport.valid = false;
            }
        }
    }

    // ---- host sync
    auto score = transport.getScore();
    if (mode == Mode::HostSync && score && score->w > 0)
    {
        bool hostPlaying = false; double ppq = 0, bpm = 120;
        if (auto* ph = getPlayHead())
            if (auto pos = ph->getPosition())
            {
                hostPlaying = pos->getIsPlaying();
                if (auto p = pos->getPpqPosition()) ppq = *p; else hostPlaying = false;
                if (auto b = pos->getBpm()) bpm = *b;
            }
        if (hostPlaying)
        {
            const int ppb = std::max (1, score->pixelsPerBeat);
            const int end = (rangeEnd < 0 || rangeEnd > score->w) ? score->w : rangeEnd;
            const int start = juce::jlimit (0, std::max (0, end - 1), rangeStart);
            const double len = std::max (1, end - start);
            const double col = ppq * ppb;
            transport.sppOverride = 60.0 * 44100.0 / (std::max (1.0, bpm) * ppb);
            if (col >= 0 && (loop || col < len))
            {
                const double target = start + (loop ? std::fmod (col, len) : col);
                double diff = std::abs (transport.getPositionColumns() - target);
                if (loop) diff = std::min (diff, len - diff);
                transport.setRange (start, end, loop);
                if (! hostWasPlaying || ! transportPlaying || diff > 1.0 || transport.isFinished() || transport.isReleasing())
                {
                    transport.setPositionColumns (target);
                    transportPlaying = true;
                }
            }
        }
        else if (hostWasPlaying && transportPlaying)
            transport.release (std::max (declick, 10.0f));
        hostWasPlaying = hostPlaying;
    }
    else
    {
        if (hostWasPlaying) transport.sppOverride = 0;
        hostWasPlaying = false;
    }

    // ---- render, splitting the block at MIDI events
    if ((int) mixL.size() < n)   // host exceeded the announced block size
    {
        mixL.resize ((size_t) n); mixR.resize ((size_t) n); tmpL.resize ((size_t) n); tmpR.resize ((size_t) n);
    }
    int done = 0;
    auto it = midi.begin();
    while (done < n)
    {
        int next = n;
        for (; it != midi.end(); ++it)
        {
            const auto meta = *it;
            if (meta.samplePosition > done) { next = std::min (n, meta.samplePosition); break; }
            if (mode == Mode::MidiNotes) handleMidi (meta.getMessage(), pitchBase, level, declick, releaseMs, loop);
        }
        if (it == midi.end()) next = n;
        const int seg = std::max (1, next - done);
        renderSegment (mixL.data() + done, mixR.data() + done, seg, pitchBase, level, declick, loop);
        done += seg;
    }
    if (filterPlaying) renderFilterPreview (mixL.data(), mixR.data(), n);

    // ---- output with soft limiter
    const float out = pOutput->load();
    float peak = 0.0f;
    auto* L = buffer.getWritePointer (0);
    auto* R = buffer.getNumChannels() > 1 ? buffer.getWritePointer (1) : nullptr;
    for (int i = 0; i < n; ++i)
    {
        float l = ps::softClip (mixL[(size_t) i] * out), r = ps::softClip (mixR[(size_t) i] * out);
        if (R) { L[i] = l; R[i] = r; } else L[i] = 0.5f * (l + r);
        peak = std::max (peak, std::max (std::abs (l), std::abs (r)));
    }

    // ---- report to the GUI
    bool any = transportPlaying;
    double pos = transport.getPositionColumns();
    juce::uint64 newest = 0;
    for (auto& v : voices)
        if (v.active)
        {
            any = true;
            if (! transportPlaying && v.order > newest) { newest = v.order; pos = v.synth.getPositionColumns(); }
        }
    sounding = any;
    position = pos;
    filterSounding = filterPlaying;
    filterPosSamples = filterEngine.position();
    filterLength = audioFilterSource ? audioFilterSource->length() : 0;
    meter = std::max (peak, meter.load() * 0.8f);
}

// ---------------------------------------------------------- Image Filter ----
void PictosynthProcessor::renderFilterPreview (float* L, float* R, int n)
{
    if (! audioFilterSource) { filterPlaying = false; return; }
    // use the rate given to prepareToPlay (getSampleRate() can be 0 when a host or test calls prepareToPlay directly)
    const double devRate = currentSampleRate > 0 ? currentSampleRate : 44100.0;
    const double ratio = juce::jlimit (1.0 / 16.0, 16.0, audioFilterSource->sampleRate / devRate);
    if (std::abs (ratio - 1.0) < 1e-9)
    {
        filterEngine.process (tmpL.data(), tmpR.data(), n);
        for (int i = 0; i < n; ++i) { L[i] += tmpL[(size_t) i]; R[i] += tmpR[(size_t) i]; }
    }
    else
    {
        // linear-interpolating resampler from the sound's rate to the device rate
        for (int i = 0; i < n; ++i)
        {
            while (resampleFrac >= 1.0)
            {
                rsL0 = rsL1; rsR0 = rsR1;
                filterEngine.process (&rsL1, &rsR1, 1);
                resampleFrac -= 1.0;
            }
            const float f = (float) resampleFrac;
            L[i] += rsL0 + (rsL1 - rsL0) * f;
            R[i] += rsR0 + (rsR1 - rsR0) * f;
            resampleFrac += ratio;
        }
    }
    if (filterEngine.finished()) filterPlaying = false;
}

void PictosynthProcessor::updateFilterPicture()
{
    std::shared_ptr<const ps::FilterPicture> p = ps::FilterPicture::build (filterDoc.canvas, filterDoc.tuning);
    filterKeepAlive.push_back (p);
    while (filterKeepAlive.size() > 6) filterKeepAlive.pop_front();
    std::lock_guard<std::mutex> lk (handover);
    pendingFilterPicture = std::move (p);
    hasPendingFilterPicture = true;
}

void PictosynthProcessor::setFilterSource (std::shared_ptr<const FilterSource> s)
{
    filterSource = s;
    filterKeepAlive.push_back (s);
    while (filterKeepAlive.size() > 6) filterKeepAlive.pop_front();
    std::lock_guard<std::mutex> lk (handover);
    pendingFilterSource = std::move (s);
    hasPendingFilterSource = true;
    filterLength = filterSource ? filterSource->length() : 0;
}

bool PictosynthProcessor::loadFilterSource (const juce::File& f, juce::String& error)
{
    std::unique_ptr<juce::AudioFormatReader> reader (filterDoc.formats.createReaderFor (f));
    if (! reader) { error = "Unsupported or unreadable sound file: " + f.getFileName(); return false; }
    const auto maxLen = (juce::int64) (reader->sampleRate * 600.0);
    if (reader->lengthInSamples < 16) { error = "The sound is empty"; return false; }
    if (reader->lengthInSamples > maxLen) { error = "Sounds up to 10 minutes can be filtered"; return false; }
    const int len = (int) reader->lengthInSamples;
    juce::AudioBuffer<float> buf ((int) juce::jmin (2u, reader->numChannels), len);
    reader->read (&buf, 0, len, 0, true, true);
    auto s = std::make_shared<FilterSource>();
    s->file = f;
    s->sampleRate = reader->sampleRate;
    s->left.assign (buf.getReadPointer (0), buf.getReadPointer (0) + len);
    if (buf.getNumChannels() > 1) s->right.assign (buf.getReadPointer (1), buf.getReadPointer (1) + len);
    stopFilter();
    setFilterSource (s);
    return true;
}

void PictosynthProcessor::playFilter (double fromColumn)
{
    const int len = filterSource ? filterSource->length() : 0;
    const int w = std::max (1, filterDoc.canvas.width());
    std::lock_guard<std::mutex> lk (handover);
    pendingFilterTransport = { true, true, (int) juce::jlimit (0.0, (double) std::max (0, len - 1), fromColumn / w * len) };
    filterSounding = len > 0;
}

void PictosynthProcessor::stopFilter()
{
    std::lock_guard<std::mutex> lk (handover);
    pendingFilterTransport = { true, false, 0 };
    filterSounding = false;
}

double PictosynthProcessor::filterPositionColumns() const
{
    const int len = filterLength.load();
    return len > 0 ? (double) filterPosSamples.load() / len * filterDoc.canvas.width() : 0.0;
}

std::shared_ptr<PictosynthProcessor::FilterSource> PictosynthProcessor::filterSourceSamples (std::shared_ptr<const FilterSource> s) const
{
    if (! s) return nullptr;
    auto pic = ps::FilterPicture::build (filterDoc.canvas, filterDoc.tuning);
    auto out = std::make_shared<FilterSource>();
    out->file = s->file;
    out->sampleRate = s->sampleRate;
    std::vector<float> l, r;
    ps::renderImageFilter (pic, s->left.data(), s->right.empty() ? nullptr : s->right.data(), s->length(), s->sampleRate, l, r);
    out->left = std::move (l);
    out->right = std::move (r);
    return out;
}

static bool writeWav (const juce::File& f, const std::vector<float>& l, const std::vector<float>& r, double sr, juce::String& error)
{
    juce::AudioBuffer<float> buf (2, (int) l.size());
    float peak = 0;
    for (size_t i = 0; i < l.size(); ++i) peak = std::max (peak, std::max (std::abs (l[i]), std::abs (r[i])));
    const float g = peak > 0.999f ? 0.97f / peak : 1.0f;      // overflow handler: never clip
    for (size_t i = 0; i < l.size(); ++i) { buf.setSample (0, (int) i, l[i] * g); buf.setSample (1, (int) i, r[i] * g); }
    f.deleteFile();
    std::unique_ptr<juce::OutputStream> os = std::make_unique<juce::FileOutputStream> (f);
    if (! static_cast<juce::FileOutputStream*> (os.get())->openedOk()) { error = "Cannot write " + f.getFullPathName(); return false; }
    juce::WavAudioFormat wav;
    auto w = wav.createWriterFor (os, juce::AudioFormatWriterOptions().withSampleRate (sr).withNumChannels (2).withBitsPerSample (24));
    if (! w) { error = "Cannot create the WAV writer"; return false; }
    return w->writeFromAudioSampleBuffer (buf, 0, buf.getNumSamples());
}

bool PictosynthProcessor::renderFilterToFile (const juce::File& out, juce::String& error)
{
    if (! filterSource) { error = "Load a sound to filter first"; return false; }
    auto res = filterSourceSamples (filterSource);
    const auto& r = res->right.empty() ? res->left : res->right;
    return writeWav (out, res->left, r, res->sampleRate, error);
}

bool PictosynthProcessor::applyFilterToSource (juce::String& error)
{
    if (! filterSource) { error = "Load a sound to filter first"; return false; }
    auto res = filterSourceSamples (filterSource);
    stopFilter();
    setFilterSource (res);
    return true;
}

int PictosynthProcessor::processFolder (const juce::File& folder, juce::String& error)
{
    auto outDir = folder.getChildFile ("Pictosynth filtered");
    outDir.createDirectory();
    int written = 0;
    for (auto& f : folder.findChildFiles (juce::File::findFiles, false, filterDoc.formats.getWildcardForAllFormats()))
    {
        std::unique_ptr<juce::AudioFormatReader> reader (filterDoc.formats.createReaderFor (f));
        if (! reader || reader->lengthInSamples < 16 || reader->lengthInSamples > (juce::int64) (reader->sampleRate * 600.0)) continue;
        const int len = (int) reader->lengthInSamples;
        juce::AudioBuffer<float> buf ((int) juce::jmin (2u, reader->numChannels), len);
        reader->read (&buf, 0, len, 0, true, true);
        auto s = std::make_shared<FilterSource>();
        s->sampleRate = reader->sampleRate;
        s->left.assign (buf.getReadPointer (0), buf.getReadPointer (0) + len);
        if (buf.getNumChannels() > 1) s->right.assign (buf.getReadPointer (1), buf.getReadPointer (1) + len);
        auto res = filterSourceSamples (s);
        juce::String e;
        if (writeWav (outDir.getChildFile (f.getFileNameWithoutExtension() + " filtered.wav"), res->left,
                      res->right.empty() ? res->left : res->right, res->sampleRate, e)) ++written;
        else error = e;
    }
    return written;
}

// ------------------------------------------------------------------ state ----
static const char stateMagic[4] = { 'P', 'X', 'S', '1' };

void PictosynthProcessor::getStateInformation (juce::MemoryBlock& dest)
{
    syncDocFromParams();
    juce::XmlElement root ("PictosynthState");
    root.setAttribute ("editorW", editorWidth);
    root.setAttribute ("editorH", editorHeight);
    root.setAttribute ("editorRoom", editorRoom);
    root.addChildElement (doc.createXml().release());
    if (auto p = params.copyState().createXml()) root.addChildElement (p.release());
    {
        auto* f = root.createNewChildElement ("ImageFilter");
        if (filterSource) f->setAttribute ("source", filterSource->file.getFullPathName());
        f->addChildElement (filterDoc.createXml().release());
    }

    juce::MemoryOutputStream mo (dest, false);
    mo.write (stateMagic, 4);
    juce::GZIPCompressorOutputStream gz (mo, 6);
    gz << root.toString();
}

void PictosynthProcessor::setStateInformation (const void* data, int size)
{
    if (size < 8 || std::memcmp (data, stateMagic, 4) != 0) return;
    juce::MemoryInputStream mi (static_cast<const char*> (data) + 4, (size_t) size - 4, false);
    juce::GZIPDecompressorInputStream gz (mi);
    auto xml = juce::parseXML (gz.readEntireStreamAsString());
    if (! xml || ! xml->hasTagName ("PictosynthState")) return;

    editorWidth = xml->getIntAttribute ("editorW", editorWidth);
    editorHeight = xml->getIntAttribute ("editorH", editorHeight);
    editorRoom = juce::jlimit (0, 1, xml->getIntAttribute ("editorRoom", 0));
    if (auto* p = xml->getChildByName (params.state.getType()))
        params.replaceState (juce::ValueTree::fromXml (*p));
    if (auto* d = xml->getChildByName ("PictosynthProject"))
    {
        juce::String err;
        doc.restoreFromXml (*d, err, false);
        doc.file = juce::File();
    }
    if (auto* fe = xml->getChildByName ("ImageFilter"))
    {
        juce::String err;
        if (auto* fd = fe->getChildByName ("PictosynthProject")) filterDoc.restoreFromXml (*fd, err, false);
        juce::File src (fe->getStringAttribute ("source"));
        if (src.existsAsFile() && (! filterSource || filterSource->file != src)) loadFilterSource (src, err);
    }
    updateFilterPicture();
    syncDocFromParams();
    updateScore();
    updateSynthSettings();
    auto s = doc.selection;
    setPlayRange (s.isEmpty() ? 0 : s.x0, s.isEmpty() ? -1 : s.x1);
}

juce::AudioProcessorEditor* PictosynthProcessor::createEditor() { return new PictosynthEditor (*this); }

// This creates new instances of the plugin.
juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new PictosynthProcessor(); }
