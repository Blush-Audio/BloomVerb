# Bloom Verb

![Bloom Verb](docs/images/bloom-verb.jpg)

Ten bloom and reverse reverbs from a late-80s rack unit, rebuilt from the original programs, with a gritty Hardware engine and a clean Hi-Fi one.

A free plug-in by [Blush Audio](https://www.blushaudio.co.uk): AU and VST3 on macOS, VST3 on Windows and Linux.

## Download

| System | Download | Formats |
|---|---|---|
| macOS 11 or later (Apple silicon and Intel) | [BloomVerb-macOS.pkg](https://github.com/Blush-Audio/BloomVerb/releases/latest/download/BloomVerb-macOS.pkg) | AU, VST3 |
| Windows 10 or later, x64 | [BloomVerb-Windows.zip](https://github.com/Blush-Audio/BloomVerb/releases/latest/download/BloomVerb-Windows.zip) | VST3 |
| Linux x86_64 | [BloomVerb-Linux.tar.gz](https://github.com/Blush-Audio/BloomVerb/releases/latest/download/BloomVerb-Linux.tar.gz) | VST3 |

Earlier versions and the release notes are on the [Releases](https://github.com/Blush-Audio/BloomVerb/releases) page.

## Installation

### macOS
1. Open `BloomVerb-macOS.pkg` and follow the installer. It's signed and notarised by Apple.
2. It installs the AU to `/Library/Audio/Plug-Ins/Components` and the VST3 to `/Library/Audio/Plug-Ins/VST3`.
3. Restart your DAW, or rescan plug-ins. Bloom Verb is under **Blush Audio**.

### Windows
1. Unzip `BloomVerb-Windows.zip`.
2. Copy the `Bloom Verb.vst3` folder into `C:\Program Files\Common Files\VST3`.
3. Rescan plug-ins in your DAW.

### Linux
1. Extract `BloomVerb-Linux.tar.gz`.
2. Copy the `Bloom Verb.vst3` folder into `~/.vst3` (just for you) or `/usr/lib/vst3` (all users).
3. Rescan plug-ins in your DAW.

### Uninstalling
Delete `Bloom Verb.component` and `Bloom Verb.vst3` from the folders above.

## Licence and credits

Copyright © 2026 Blush Audio.

Bloom Verb is free software: you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, either version 3 of the License, or (at your option) any later version. It is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See [`LICENSE`](LICENSE) for the full text. To build it yourself, see [`docs/Development.md`](docs/Development.md).

- **Third-party code** compiled into the plug-in (JUCE, used under the GNU AGPL v3; the VST3 SDK; AudioUnitSDK; and JUCE's bundled libraries) is listed with its licences in [`THIRD-PARTY-NOTICES.md`](THIRD-PARTY-NOTICES.md), which ships with every release.
- **Program data.** The delay, tap and coefficient tables for programs 40–49 come from the decompiled programs in thement's [midiverb_emulator](https://github.com/thement/midiverb_emulator) (GPL-3.0). Thank you to its author. None of the emulator's code is included; it was also used, offline, to check the core model sample for sample.
- **Trademarks.** "Blush Audio", "Bloom Verb" and the Blush Audio wordmark are trademarks of Blush Audio and are not licensed under the GPL. If you distribute a modified version, please give it a different name and replace `Assets/wordmark.png`.
