// Minimal CLAP host used to check the built Pictosynth.clap:
// entry/factory, descriptor, init/activate, note ports, params, state load,
// note playback with pitch check, transposition, note end, state save.
//
//   pictosynth_clap_test <Pictosynth.clap> <state file from `Pictosynth --export-state`>
#include <clap/clap.h>
#include <cstdio>
#include <cstring>
#include <cmath>
#include <complex>
#include <fstream>
#include <string>
#include <vector>
#include <algorithm>
#include <iterator>
#if defined(_WIN32)
 #define NOMINMAX
 #include <windows.h>
#else
 #include <dlfcn.h>
#endif

static int fails = 0;
static void expect (bool ok, const std::string& what)
{
    std::printf ("%s  %s\n", ok ? "PASS" : "FAIL", what.c_str());
    if (! ok) ++fails;
}

// ------------------------------------------------------------- the host ----
static const void* hostGetExtension (const clap_host_t*, const char*) { return nullptr; }
static void hostNoop (const clap_host_t*) {}
static clap_host_t host { CLAP_VERSION, nullptr, "pictosynth-clap-test", "test", "", "1.0",
                          hostGetExtension, hostNoop, hostNoop, hostNoop };

// ---------------------------------------------------------- event lists ----
struct InEvents
{
    std::vector<clap_event_note_t> notes;
    clap_input_events_t list { this, &InEvents::size, &InEvents::get };
    static uint32_t size (const clap_input_events_t* l) { return (uint32_t) static_cast<InEvents*> (l->ctx)->notes.size(); }
    static const clap_event_header_t* get (const clap_input_events_t* l, uint32_t i) { return &static_cast<InEvents*> (l->ctx)->notes[i].header; }
    void note (uint16_t type, int16_t key, double vel, uint32_t time)
    {
        clap_event_note_t e {};
        e.header = { sizeof (e), time, CLAP_CORE_EVENT_SPACE_ID, type, 0 };
        e.note_id = -1; e.port_index = 0; e.channel = 0; e.key = key; e.velocity = vel;
        notes.push_back (e);
    }
};
static bool tryPush (const clap_output_events_t*, const clap_event_header_t*) { return true; }
static clap_output_events_t outEvents { nullptr, tryPush };

// --------------------------------------------------------------- streams ----
struct InStream
{
    std::vector<char> data; size_t pos = 0;
    clap_istream_t s { this, &InStream::read };
    static int64_t read (const clap_istream_t* st, void* buf, uint64_t size)
    {
        auto* self = static_cast<InStream*> (st->ctx);
        size_t n = std::min<size_t> ((size_t) size, self->data.size() - self->pos);
        std::memcpy (buf, self->data.data() + self->pos, n); self->pos += n;
        return (int64_t) n;
    }
};
struct OutStream
{
    std::vector<char> data;
    clap_ostream_t s { this, &OutStream::write };
    static int64_t write (const clap_ostream_t* st, const void* buf, uint64_t size)
    {
        auto* self = static_cast<OutStream*> (st->ctx);
        self->data.insert (self->data.end(), (const char*) buf, (const char*) buf + size);
        return (int64_t) size;
    }
};

static double peakHz (const std::vector<float>& x, double sr)
{
    size_t n = 1; while (n < x.size()) n <<= 1;
    std::vector<std::complex<double>> a (n);
    for (size_t i = 0; i < x.size(); ++i) a[i] = x[i] * (0.5 - 0.5 * std::cos (2 * M_PI * (double) i / (double) (x.size() - 1)));
    for (size_t i = 1, j = 0; i < n; ++i) { size_t bit = n >> 1; for (; j & bit; bit >>= 1) j ^= bit; j ^= bit; if (i < j) std::swap (a[i], a[j]); }
    for (size_t len = 2; len <= n; len <<= 1)
    {
        std::complex<double> wl (std::cos (-2 * M_PI / (double) len), std::sin (-2 * M_PI / (double) len));
        for (size_t i = 0; i < n; i += len)
        {
            std::complex<double> w (1, 0);
            for (size_t k = 0; k < len / 2; ++k) { auto u = a[i + k], v = a[i + k + len / 2] * w; a[i + k] = u + v; a[i + k + len / 2] = u - v; w *= wl; }
        }
    }
    size_t best = 1;
    for (size_t k = 1; k < n / 2; ++k) if (std::abs (a[k]) > std::abs (a[best])) best = k;
    return (double) best * sr / (double) n;
}

int main (int argc, char** argv)
{
    if (argc < 3) { std::printf ("usage: %s <plugin.clap> <state>\n", argv[0]); return 2; }
    std::string path = argv[1];
   #if defined(__APPLE__)
    std::string bin = path + "/Contents/MacOS/Pictosynth";
   #else
    std::string bin = path;
   #endif
   #if defined(_WIN32)
    HMODULE lib = LoadLibraryA (bin.c_str());
    auto* entry = lib ? (const clap_plugin_entry_t*) GetProcAddress (lib, "clap_entry") : nullptr;
   #else
    void* lib = dlopen (bin.c_str(), RTLD_NOW | RTLD_LOCAL);
    if (! lib) std::printf ("dlopen: %s\n", dlerror());
    auto* entry = lib ? (const clap_plugin_entry_t*) dlsym (lib, "clap_entry") : nullptr;
   #endif
    expect (entry != nullptr, "clap_entry exported");
    if (! entry) return 1;
    expect (clap_version_is_compatible (entry->clap_version) && entry->init (path.c_str()), "entry init, CLAP version compatible");

    auto* factory = (const clap_plugin_factory_t*) entry->get_factory (CLAP_PLUGIN_FACTORY_ID);
    expect (factory && factory->get_plugin_count (factory) == 1, "plugin factory with one plug-in");
    auto* d = factory->get_plugin_descriptor (factory, 0);
    std::printf ("      id %s, name %s, vendor %s, version %s, features:", d->id, d->name, d->vendor, d->version);
    bool instrument = false;
    for (auto f = d->features; f && *f; ++f) { std::printf (" %s", *f); instrument |= std::strcmp (*f, CLAP_PLUGIN_FEATURE_INSTRUMENT) == 0; }
    std::printf ("\n");
    expect (std::string (d->id) == "org.pictosynth.pictosynth" && instrument, "descriptor id and instrument feature");

    auto* plugin = factory->create_plugin (factory, &host, d->id);
    expect (plugin && plugin->init (plugin), "create + init");
    if (! plugin) return 1;

    auto* params = (const clap_plugin_params_t*) plugin->get_extension (plugin, CLAP_EXT_PARAMS);
    auto* state = (const clap_plugin_state_t*) plugin->get_extension (plugin, CLAP_EXT_STATE);
    auto* notePorts = (const clap_plugin_note_ports_t*) plugin->get_extension (plugin, CLAP_EXT_NOTE_PORTS);
    auto* audioPorts = (const clap_plugin_audio_ports_t*) plugin->get_extension (plugin, CLAP_EXT_AUDIO_PORTS);
    expect (params && state && notePorts && audioPorts, "params, state, note-ports and audio-ports extensions");

    uint32_t transposeId = 0; bool haveTranspose = false;
    if (params)
    {
        uint32_t n = params->count (plugin);
        std::printf ("      %u params:", n);
        for (uint32_t i = 0; i < n; ++i)
        {
            clap_param_info_t info {};
            params->get_info (plugin, i, &info);
            std::printf (" [%s %.0f..%.0f]", info.name, info.min_value, info.max_value);
            if (std::string (info.name) == "Transpose") { transposeId = info.id; haveTranspose = true; }
        }
        std::printf ("\n");
        expect (n >= 9 && haveTranspose, "parameters exposed");
    }
    if (notePorts) expect (notePorts->count (plugin, true) >= 1, "has a note input port");
    if (audioPorts)
    {
        clap_audio_port_info_t ap {};
        audioPorts->get (plugin, 0, false, &ap);
        expect (audioPorts->count (plugin, false) == 1 && ap.channel_count == 2, "one stereo audio output");
    }

    // load the demo state (MIDI-notes mode)
    std::ifstream sf (argv[2], std::ios::binary);
    InStream is; is.data.assign (std::istreambuf_iterator<char> (sf), {});
    expect (state && state->load (plugin, &is.s), "state load (" + std::to_string (is.data.size()) + " bytes)");

    const double sr = 48000; const uint32_t bs = 512;
    expect (plugin->activate (plugin, sr, 32, bs), "activate");
    expect (plugin->start_processing (plugin), "start processing");

    std::vector<float> L (bs), R (bs);
    float* chans[2] = { L.data(), R.data() };
    clap_audio_buffer_t out {};
    out.data32 = chans; out.channel_count = 2;
    clap_process_t proc {};
    proc.steady_time = 0; proc.frames_count = bs;
    proc.audio_outputs = &out; proc.audio_outputs_count = 1;
    proc.out_events = &outEvents;

    auto run = [&] (InEvents& ev, int blocks, std::vector<float>* rec, double* energy)
    {
        for (int b = 0; b < blocks; ++b)
        {
            proc.in_events = &ev.list;
            plugin->process (plugin, &proc);
            ev.notes.clear();
            proc.steady_time += bs;
            for (uint32_t i = 0; i < bs; ++i)
            {
                if (energy) *energy += L[i] * L[i] + R[i] * R[i];
                if (rec) rec->push_back (L[i]);
            }
        }
    };

    InEvents ev;
    double e0 = 0; run (ev, 4, nullptr, &e0);
    expect (e0 == 0.0, "silent before notes");

    ev.note (CLAP_EVENT_NOTE_ON, 60, 0.9, 0);
    std::vector<float> rec; double e1 = 0;
    run (ev, (int) (1.5 * sr / bs), &rec, &e1);
    double f1 = peakHz (rec, sr);
    std::printf ("      note 60: energy %.1f, dominant %.1f Hz\n", e1, f1);
    expect (e1 > 10 && (std::abs (f1 - 110) < 2 || std::abs (f1 - 220) < 2), "note plays the picture at its painted pitch");

    ev.note (CLAP_EVENT_NOTE_OFF, 60, 0.0, 0);
    double eTail = 0; run (ev, 10, nullptr, nullptr); run (ev, 2, nullptr, &eTail);
    expect (eTail == 0.0, "note-off ends the sound");

    ev.note (CLAP_EVENT_NOTE_ON, 67, 0.9, 0);
    rec.clear(); run (ev, (int) (1.5 * sr / bs), &rec, nullptr);
    double f2 = peakHz (rec, sr);
    std::printf ("      note 67: dominant %.1f Hz (ratio %.3f, expected 1.498)\n", f2, f2 / f1);
    expect (std::abs (f2 / f1 - 1.4983) < 0.03, "note 67 transposes a fifth up");
    ev.note (CLAP_EVENT_NOTE_OFF, 67, 0.0, 0); run (ev, 10, nullptr, nullptr);

    if (params && haveTranspose)
    {
        double v = 0;
        params->get_value (plugin, transposeId, &v);
        expect (std::abs (v - 0.5) < 1e-6, "Transpose reads 0 st (normalised 0.5) after state load");
    }

    OutStream os;
    bool saved = state && state->save (plugin, &os.s);
    expect (saved && os.data.size() > 100, "state save (" + std::to_string (os.data.size()) + " bytes)");

    plugin->stop_processing (plugin);
    plugin->deactivate (plugin);
    plugin->destroy (plugin);
    entry->deinit();
    std::printf ("%s (%d failures)\n", fails ? "CLAP TEST FAILED" : "CLAP TEST OK", fails);
    return fails ? 1 : 0;
}
