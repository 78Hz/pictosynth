# Pictosynth

**Paint sound.** Pictosynth is a cross-platform image-to-sound synthesizer, inspired by the *Image Synth* and *Image Filter* rooms in U&I Software's MetaSynth. It runs as a **standalone app** and as **VST3, AU, AUv3, AAX, LV2 and CLAP** plug-ins on Windows, macOS and Linux.

| Picture | Sound |
|---|---|
| x (left → right) | time |
| y (bottom → top) | pitch, through the selected *tuning space* |
| brightness | amplitude |
| red / green | left / right (yellow = centre) |
| blue (grid layer) | guides only, never heard |

![screenshot](docs/screenshot.png)

## Formats and platforms

| | Windows | macOS | Linux |
|---|:-:|:-:|:-:|
| Standalone app | ✅ ASIO, WASAPI, DirectSound | ✅ CoreAudio | ✅ ALSA, JACK |
| VST3 | ✅ | ✅ | ✅ |
| CLAP | ✅ | ✅ | ✅ |
| LV2 | ✅ | ✅ | ✅ |
| AU (v2) | – | ✅ | – |
| AUv3 | – | ✅ (Xcode generator) | – |
| AAX | ✅ ¹ | ✅ ¹ | – |

¹ AAX plug-ins load in Pro Tools Developer as built. Release Pro Tools needs them signed with PACE/iLok, which requires an Avid developer account.

VST2 is not offered: Steinberg discontinued its SDK.

macOS builds are universal (Apple Silicon + Intel). The standalone app also takes MIDI input from connected keyboards.

## Playback modes (plug-in and standalone)

| Mode | What happens |
|---|---|
| **Free (Play button)** | Play/Stop in the window plays the picture, or the selection. Default in the standalone app. |
| **Host sync** | The picture follows the DAW timeline. Pixels per beat sets how many columns one beat covers; the DAW's tempo sets the speed. |
| **MIDI notes** | Each note plays the picture from the start (or from the selection), transposed relative to *Root note* (default C3). Polyphonic, up to 8 voices, with velocity and a note-off release. Default in plug-ins. |

Automatable parameters: Playback Mode, Level, Declick, Note Release, Transpose, Root Note, Loop, Output, Voices. The picture, tuning, tempo and instrument are saved in the host project with the plug-in state.

## Installing a build

Download the zip for your OS from the repository's **Actions** tab (every push), or from **Releases** (tagged versions). Then copy each plug-in to its folder:

| Format | Windows | macOS | Linux |
|---|---|---|---|
| VST3 | `C:\Program Files\Common Files\VST3` | `~/Library/Audio/Plug-Ins/VST3` | `~/.vst3` |
| CLAP | `C:\Program Files\Common Files\CLAP` | `~/Library/Audio/Plug-Ins/CLAP` | `~/.clap` |
| LV2 | `%APPDATA%\LV2` | `~/Library/Audio/Plug-Ins/LV2` | `~/.lv2` |
| AU | – | `~/Library/Audio/Plug-Ins/Components` | – |
| AAX | `C:\Program Files\Common Files\Avid\Audio\Plug-Ins` | `/Library/Application Support/Avid/Audio/Plug-Ins` | – |

CI builds are not code-signed. On macOS, clear the download quarantine first:

```
xattr -dr com.apple.quarantine Pictosynth.app *.component *.vst3 *.clap *.lv2
```

On Windows, SmartScreen may warn once.

## Building from source

Requirements: CMake ≥ 3.22 and a C++17 compiler (Visual Studio 2022, Xcode 15+, or GCC 11+/Clang 14+).

```bash
git clone --recurse-submodules https://github.com/78Hz/pictosynth.git
cd pictosynth
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --config Release --parallel
ctest --test-dir build -C Release
```

Everything ends up in `build/Pictosynth_artefacts/Release/<Format>/`.

- **Linux packages:** `sudo apt install ninja-build libasound2-dev libjack-jackd2-dev libx11-dev libxrandr-dev libxinerama-dev libxcursor-dev libxext-dev libxi-dev libxcomposite-dev libxrender-dev libfreetype-dev libfontconfig1-dev libgl1-mesa-dev`
- **macOS universal build:** add `-DCMAKE_OSX_ARCHITECTURES="arm64;x86_64"`.
- **AUv3:** configure with `-G Xcode`.
- **Without submodules:** CMake downloads JUCE 9.0.7 and clap-juce-extensions itself.

| CMake option | Default | |
|---|---|---|
| `PICTOSYNTH_ASIO` | ON | ASIO in the Windows standalone app (headers ship with JUCE) |
| `PICTOSYNTH_JACK` | ON | JACK in the Linux standalone app |
| `PICTOSYNTH_CLAP` | ON | CLAP plug-in |
| `PICTOSYNTH_LV2` | ON | LV2 plug-in |
| `PICTOSYNTH_AAX` | ON | AAX plug-in (Windows/macOS) |
| `PICTOSYNTH_UNITY` | OFF | Unity game-engine plug-in (experimental; Unity sends no MIDI) |
| `PICTOSYNTH_HOST_TESTS` | ON | Build the plug-in host tests |

### Tests

- `core_tests`: 114 checks on the engine (pitch, amplitude, panning, timing, aliasing, analysis, brushes, MIDI transposition, tempo override, release, every instrument type).
- `Pictosynth --selftest <dir>`: 50 checks on the app and the plug-in processor (projects, files, undo, live edits on the audio thread, MIDI polyphony, host sync with a simulated DAW playhead, state round trip).
- `pictosynth_host_test <plugin> [state]`: a minimal DAW that loads the built **VST3 / LV2 / AU** through JUCE's hosting code. It checks the parameters, MIDI playback pitch, transposition, automation, state, a sample-rate change and the editor.
- `pictosynth_clap_test <plugin.clap> <state>`: a minimal **CLAP** host written against the CLAP headers.
- CI runs all of the above on Windows, macOS and Linux, plus Apple's `auval` on the AU.

Other command-line options: `--demo`, `--open <file>`, `--render <out.wav>`, `--screenshot <out.png>`, `--export-state <file>`, `--room filter`, `--filter-source <sound>`.

## Features

**Picture and layers**
- Any size up to 32768 × 4096, stereo (R/G) or mono.
- Pixel data is 32-bit float, which is finer than the original's 16-bit option.
- Multiple image layers, composited by *maximum*, plus a blue **grid layer**.
- New / duplicate / merge down / delete / show-hide layers.
- Resize by scaling or by crop/extend (pitch stays anchored to the bottom).
- Multi-level undo/redo, kept to about 400 MB of history.

**Tuning spaces**
- Semitones (default), Whole Tones, Quartertones, Micro 8/12/16/32/50.
- Major, Minor Harmonic / Melodic / Natural, Pentatonic, Pythagorean, Just Major, Harmonic 16/32.
- Exponential (row *n* = harmonic *n*).
- **Custom** tunings from Scala `.scl` files (cents, ratios or decimals; 1–1024 steps; any period). They can be exported again.
- Master pitch from A-2 to A12 in semitone steps (default A2 = 220 Hz), plus a bottom-octave offset.
- Hovering shows the note, cents offset, Hz, time and bar.beat for any pixel.

**Tempo / duration**
- BPM, pixels per beat, beats per bar, SPP and seconds are linked: edit any one and the others follow.
- SPP is always measured at 44.1 kHz, so duration doesn't depend on the device's sample rate.

**Instruments**
- **WaveSynth:** wavetable oscillator per row.
- **GrainSynth:** grain window × wavetable, with formant, grain length, five grain shapes and a formant sweep.
- **MultiWave:** three oscillators (level, pitch %, detune) in 8 modes: parallel, FM, FM chain, phase distortion, waveshaper, pulse width, fuzzy, and A+B attack / C sustain.
- **Sampler:** one sample pitched to each row from its base pitch (read from the file name, e.g. `Piano C3.wav`). One-shot, loop, crossfaded loop, or the file's own loop points.
- **MultiSampler:** up to 32 samples with key ranges, set automatically from note names in the file names.
- All instruments: gain, plus attack and release applied when a pixel note starts and ends. Samples are stored inside the project and the plug-in state.

**WaveSynth details**
- 2048-sample wavetable with band-limited mip levels, so high notes don't alias.
- Presets: Sine, Triangle, Saw, Square, Organ, Bell, Hollow, Pulse 25%.
- Draw your own waveform; Normalize / Reverse / Low-pass / High-pass / smooth the loop join.
- Phase randomization: None, Small/Large Mono, Small/Large Stereo.
- De-click ramp between columns, and a level control.

**Brushes**
- Pen, Air, Filter (×0–2), Harmonics (fundamental + 5 overtones), Attack, Smooth, Spray, Decay, Note (snaps to the grid), Line (full width), Smear, Smear Brighter, Clone, Eraser, and Select.
- Brush modes: Dot, Line and Repeat (repeats every *n* px).
- Width/height, brightness and a pan colour (red ↔ yellow ↔ green), plus the tool grid (snap X/Y).
- Alt-click eyedropper. Shift constrains a stroke to one pitch row.

**Transfer modes** (painting and paste/combine): Maximum, Blend, Additive, Subtractive, Multiply, Minimum, Erase, Differences, Fade in / out / in-out.

**Processes** (on the selection, or the whole layer if nothing is selected)
- **Process:** Blur, Blur More, Triangle (solarize), Noise Filter, Emboss L/R, Quantize 4, Trace Edges V/H, Repeat Twice, Reverse Time, Twice Faster/Slower, Swap Red/Green, Invert, Normalize, Smooth, Smooth Decay/Attack, Interpolate.
- **Pitch:** Remap to Octaves & Fifths, Lower Even/Odd Lines, Add Fundamental, Add Harmonics (5/30), Expand 2/4/12, Contract, Invert Pitch, Harmonic Maximum, Transpose Octave/Fifth up/down. Transposition works in any tuning because it goes through frequencies.
- **Hot Filters** (interval = ¼ beat): Motion Blur, Quantize to Grid, Echo, Pre-Echo, Reverb, Repeat, Grid Filter, Pulse, Saw, Shorten, Attacks.
- **Scale:** Fit to, or Filter to, 11 scales in any key. "Chromatic" snaps microtonal rows to the nearest semitone.
- **Edit:** Cut/Copy/Paste, Paste & Combine in any transfer mode, Fill, Contrast ±, Luminance ±. Arrows nudge the selection; Page Up/Down transposes by an octave (with Shift, a fifth).
- **Grid:** Default grid (octave + beat/bar lines), Add beat lines, Octaves grid, Echo current layer (optionally into every octave), Clear, Filter layer with grid or inverse grid.

**Amplitude map and displacement**
- **Amplitude Map:** a gain curve over pixel height (left = bottom row, right = top row; the middle line = unchanged, top = +12 dB), plus an overall Gain % (100% = 0 dB). Applied to the Image Synth.
- **Displacement Map** (Process menu): bends the selection with a grey map. Grey = no movement, white moves notes up / later, black down / earlier; the time and pitch amounts are in pixels. Anti-alias gives smooth bends, off gives stepped ones. Maps: vibrato, fast vibrato, pitch bend up/down, strum, waves, ripple, smooth noise, random steps, the grid layer, or any image file.

**Presets**
- Presets are complete sound pictures: image, instrument (with samples), tuning, tempo and amplitude map.
- They're stored as `.pxs` files in library folders under your user settings folder (Presets > Show Presets Folder).
- Step through them with the ◀ ▶ buttons, the preset selector, or the `[` and `]` keys.
- The Presets menu can add, save, delete, create libraries, switch libraries and reinstall the factory presets.
- A **Factory** library of 10 original presets is created on first launch: demo, grain choir, FM bells, harmonic drone, pulse arp, vibrato strings, endless glissando, micro cluster, PD bass, granular rain.

**Image Filter room** (second tab)
- A picture works as a time-varying stereo graphic equaliser on a sound file (WAV/AIFF/FLAC/OGG, up to 10 minutes).
- Each column is one EQ setting, and the picture is stretched over the whole sound.
- Brightness sets band gain: 50% grey passes the sound unchanged, white is +12 dB, black removes the band.
- Red is the left channel and green the right.
- Rows follow the tuning space, and frequencies outside the picture follow its bottom and top rows.
- FFT overlap-add filtering; the output fades in over the first 25 ms.
- Preview in real time while you paint (resampled to the device rate if needed).
- Render to WAV; *Apply to sound* to filter the result again; *Process folder* filters every sound in a folder.
- All brushes, layers, processes and displacement maps work on filter pictures. *New Pass-Through Filter* resets to grey; *Load Demo Filter* gives a sweeping resonant band.
- The filter picture and the sound's location are saved in the plug-in state.
- Status bar: gain in dB at the cursor.

**Sound to picture**
- **Analyze Spectrum:** STFT of any WAV/AIFF/FLAC/OGG, mapped into the current tuning and picture width.
- The picture's duration is set to match the sound, so resynthesis plays at the original speed. Stereo sounds become red/green.
- Can also analyze into the grid layer.
- As with the original, this is an approximation, not an exact re-creation.

**Playback and files**
- Real-time preview with a moving playhead, live while you paint.
- Plays the selection if there is one; Loop toggle; output volume, level meter and a soft limiter.
- **Render** to 24-bit WAV/AIFF at the device sample rate, normalised so it never clips.
- Projects save as `.pxs`: every layer, the grid, tuning, tempo, instrument and comments.
- Import PNG/JPG/GIF, rescaled to the picture size (B channel → grid). Export PNG (R, G, grid → B).
- Audio/MIDI device settings (standalone).

## Conventions the manual doesn't pin down

I read the whole online manual. Where it is silent or inconsistent, these choices apply. Each is easy to change.

1. **Bottom row** = master pitch − 2 octaves for every equal/scale tuning. The manual states this only for the Major Scale; it's an adjustable *Bottom oct* control here. Exponential: row 0 = 1:1 at the same base.
2. **Micro 12** = 72 steps per octave (16.67 ¢). The manual lists both "18.75 cents" and "72 pixels per octave", which can't both be true. Every Micro-*N* is *N* steps per whole tone (48/72/96/192/300 per octave).
3. **Pythagorean** includes 27/16 to make the usual 7 notes; the manual's list shows 6 ratios.
4. **Brightness → amplitude is linear.** The manual says brightness "controls amplitude" without saying linear or dB.
5. Layers are mixed by **maximum** before synthesis.
6. Note names use **C3 = middle C** (so 220 Hz = A2), matching the manual.

## Code layout

```
src/core/      engine: pure C++17, no JUCE, unit-tested (tuning, canvas, wavetable,
               ImageSynth, analyzer, processes, brushes)
src/app/       PluginProcessor (audio thread, modes, MIDI, host sync, state),
               PluginEditor / MainComponent / CanvasView / Panels (UI), Document
               (picture, undo, files), StandaloneApp (custom standalone + CLI), SelfTest
tools/host_test/   VST3/LV2/AU host test and CLAP host test
tests/         core unit tests
ext/           JUCE 9.0.7 and clap-juce-extensions (git submodules)
.github/       CI: build + test on Windows/macOS/Linux, release zips on v* tags
```

The audio thread never blocks on the UI. It only *try-locks* a hand-over to pick up immutable picture snapshots, and those snapshots are freed on the message thread.

## Roadmap

Each phase is self-contained and builds on the core above.

| Phase | MetaSynth area | Main work |
|---|---|---|
| 2 | **Rest of the Image Synth** | ~~Instruments, Amplitude Map, displacement maps~~ (done). Scale XY / Rotate / Offset tools; Remap Colors curves; floating paste with transfer mode; oversampled render. (Presets: done.) |
| 3 | **Sample Editor** | Waveform editor (select, zoom, fades, crossfades, normalise). (The Image Filter room is done.) |
| 4 | **Effects Room** | ~25 envelope-driven effects: pitch/time, convolution, waveshaper, echoes, reverb, resonator, harmonics, granular, shuffler, VFT, chorus/phaser/flanger, dynamics, EQ, filters, ring mod. |
| 5 | **Spectrum Synth** | Analysis into partial events (amplitude/frequency/phase), event interpolation modes, harmonic brushes, formant filters, rendering to multisamples. |
| 6 | **Sequencer + Montage** | Scale-locked piano roll exported to pictures; 24-track montage with fades, track effects and mixdown. (Xx, the MIDI sequencer, is out of scope.) |

## Licence

Pictosynth is **AGPL-3.0**, which follows from JUCE's free licence tier. See `LICENSE` and `THIRD_PARTY_NOTICES.md`, which also covers ASIO, VST3, AAX and closed-source options.

"MetaSynth" is a trademark of U&I Software. Pictosynth is an independent implementation and doesn't use its code, presets, samples or artwork.
