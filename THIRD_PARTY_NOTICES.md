# Third-party components

Pictosynth is licensed under the **GNU Affero General Public License v3.0** (see `LICENSE`).
It builds on the following components:

| Component | Used for | Licence |
|---|---|---|
| [JUCE](https://github.com/juce-framework/JUCE) 9.0.7 (git submodule `ext/JUCE`) | GUI, audio devices, plug-in wrappers | AGPLv3 or commercial JUCE licence |
| Steinberg **ASIO** SDK headers (bundled inside JUCE; Windows standalone only) | ASIO audio devices | GPLv3 or Steinberg proprietary licence (dual-licensed since October 2025) |
| Steinberg **VST3** SDK (bundled inside JUCE) | VST3 plug-in | MIT (since VST 3.8) |
| Avid **AAX** SDK (bundled inside JUCE; Windows/macOS) | AAX plug-in | Avid AAX licence; distributing AAX plug-ins that load in release Pro Tools requires PACE/iLok signing |
| [LV2](https://lv2plug.in) headers (bundled inside JUCE) | LV2 plug-in | ISC |
| [CLAP](https://github.com/free-audio/clap) + [clap-juce-extensions](https://github.com/free-audio/clap-juce-extensions) (git submodule `ext/clap-juce-extensions`) | CLAP plug-in | MIT |

"VST" and "ASIO" are trademarks of Steinberg Media Technologies GmbH. "AAX" and "Pro Tools" are trademarks
of Avid Technology. "Audio Units" is a trademark of Apple Inc. "MetaSynth" is a trademark of U&I Software;
Pictosynth is an independent implementation and is not affiliated with U&I Software.

## If you want to distribute Pictosynth as closed source

All of the following would be needed:
- a commercial JUCE licence;
- Steinberg's (free) proprietary ASIO SDK licence, or build with `-DPICTOSYNTH_ASIO=OFF`;
- for AAX, an Avid developer agreement and PACE signing.
