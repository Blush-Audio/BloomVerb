# Bloom Verb: development

Bloom Verb recreates Alesis Midiverb II programs 40–49, Keith Barr's Bloom and Reverse algorithms. It is built with JUCE as a VST3 and AU plug-in (VST3 only on Windows and Linux). How the algorithms work is documented in [`Midiverb-II-Programs-45-49.md`](Midiverb-II-Programs-45-49.md).

Alesis and Midiverb are trademarks of their respective owners. Bloom Verb is not affiliated with or endorsed by them.

## Build

```sh
cmake -B build -G "Unix Makefiles" -DCMAKE_BUILD_TYPE=Release   # fetches JUCE 9.0.6
cmake --build build -j8
ctest --test-dir build                                           # DSP checks and saved-session tests
```

The plugins are copied to `~/Library/Audio/Plug-Ins/{VST3,Components}` after the build (`-DBLOOMVERB_COPY_PLUGIN=OFF` turns that off).

To make the release packages, build with `-DBLOOMVERB_COPY_PLUGIN=OFF` (and `-DCMAKE_OSX_ARCHITECTURES="arm64;x86_64"` on macOS), then run `Tools/Packaging/package.sh <macos|windows|linux> <version> build/BloomVerb_artefacts/Release dist`. On macOS this makes an installer `.pkg`; on Windows and Linux, an archive with the VST3 and install notes.

## Layout

| Path | What it is |
|---|---|
| `Source/dsp/Maths.h` | Shared constants (π) and helpers |
| `Source/dsp/DaspCore.h` | DASP16 model: 16K-word memory, truncating arithmetic, ½ all-pass chain |
| `Source/dsp/BloomProgram.h` | Programs 45 and 49 |
| `Source/dsp/ReverseProgram.h` | Programs 40, 46, 47 and 48 (four-stage reverse) |
| `Source/dsp/ShortReverseProgram.h` | Programs 41–44 (single-stage reverse) |
| `Source/dsp/MidiverbCore.h` | Program dispatch; `int16_t` (Hardware) or `float` (Hi-Fi) |
| `Source/dsp/SincResampler.h` | Kaiser-sinc resampler (host ↔ 31 250 Hz for Hi-Fi, host ↔ 125 kHz for Hardware) |
| `Source/dsp/AnalogueFilters.h` | The unit's analogue input/output circuits, and the 125 kHz converter stages that reproduce its aliasing and images |
| `Source/dsp/ProgramTransition.h` | What the old program does on a program change: a pitch bend in Hardware, a short fade in Hi-Fi |
| `Source/dsp/RateBridge.h` | Per-engine pipelines (resamplers, converters, analogue models), fixed-latency FIFO, program changes and engine switching |
| `Source/PluginProcessor.*` | Parameters, dry/wet, latency compensation |
| `Source/PluginEditor.*`, `Source/gui/` | Front panel (Midiverb II style): knobs, LEDs, 7-segment program display with a 14-segment readout line (program name, or a knob's value for 3 s after it's turned), engine keys, program keypad |
| `Tools/Packaging/` | `package.sh`: release packages (macOS `.pkg`, Windows `.zip`, Linux `.tar.gz`), each with `LICENSE` and the notices |
| `Tools/Snapshot/` | `BloomVerbSnapshot` (`-DBLOOMVERB_SNAPSHOT=ON`): renders the editor to a PNG without a host |
| `Tests/CoreTests.cpp` | Headless DSP tests: program envelopes, cross-compiler bit-exactness checksum, resamplers, latency, analogue models, Decay/Damping, program changes and engine switching |
| `Tests/StateTests.cpp` | Saved-session tests: sessions from older versions load, with removed parameters ignored |
| `Tools/ir_model.py` | Python model used for the documentation's measurements |

## Fidelity

- The Hardware engine is built on a model of the Midiverb II core that is **bit-exact** against the decompiled programs in thement's midiverb_emulator. In an offline test, 600 000 samples per program differed in 0 samples. The emulator is used only as a test oracle, and none of its code is in this project.
- The Hardware engine runs that machine with 3 extra fractional bits under each 16-bit word. It wraps and truncates the same way, but the rounding grain in the reverb is 12–18 dB quieter. The 13-bit converters and the analogue circuits are unchanged. The original 16-bit machine is kept in the code (`MidiverbCore<int16_t>`) and is still tested against the reference.
- **Engine: Hardware** adds the unit's analogue input and output filters, modelled from the original schematics, with the converters' aliasing and images ("grit"). Input stage 1 is a best fit, because the drawn values can't be right ([`Midiverb-II-Hardware-IO.md`](Midiverb-II-Hardware-IO.md) §4).
- **Engine: Hi-Fi** is the same programs in floating point, with clean rate conversion and no analogue filtering.

## Third-party notices

`THIRD-PARTY-NOTICES.md` lists the licences of everything compiled into the plug-in. Regenerate it with `Tools/Licensing/make_third_party_notices.py` after a JUCE update or a change to the enabled JUCE features.

## Licence and credits

See the [README](../README.md#licence-and-credits).
