# Collider Synth

This is Collider Synth, A unique complete synth voice module plugin for VCV rack. It has lots of types of digital synthesis on board, and it is the kind of thing I always wanted to make, so when Rack Access launched, I decided to make it. It is completely compatible with rack access and should be accessible and compatible to those blind users who are using screen readers. It was vibe coded with AI, open code specifically. I am not a software developer and I do not claim to be. If you are a user, feel free to enjoy the plugin, and if you are a developer and feel that you can make a meaningful contribution to the project, then please feel free to submit your contributions for review.

A fully RackAccess-compatible VCV Rack adaptation of the Mutable Instruments
Ambika hybrid polysynth: six voices, two digital oscillators per voice with
the full algorithm set, sub-oscillator/transient generator, fuzz and
bit-crushing, three modelled analogue filter flavours, three ADSR envelopes,
part and voice LFOs, the fourteen-slot modulation matrix with modifiers, and
original Ambika preset-file support. Every control is a standard Rack widget
with a clear spoken name and real-world values.

## Using Collider Synth with VoiceOver and RackAccess

The panel is a focused-editor design: voice, oscillator, envelope, LFO, and
modulation-matrix sections select what you are editing, and every knob
speaks real values (semitones/cents for tuning, percent, beats/Hz where
relevant).

**Oscillators (×2 per voice):** shape (spoken by name from the full Ambika
algorithm set), oscillator parameter, semitones and cents tuning, oscillator
mix balance, and crossmod operator. **Sub-oscillator** shape and level, plus
the transient generator, add weight and attack character.

**Filter:** type (three modelled analogue flavours, spoken by name), cutoff,
resonance, mode, filter envelope 2 amount, and filter LFO 2 amount.

**Envelopes and LFOs:** the generator selector chooses which envelope/LFO
generator you are editing — attack, decay, sustain, and release times, rate,
waveform, trigger mode, and rate mode — each spoken in seconds or Hz as
appropriate. Part and voice LFOs follow the same pattern.

**Modulation matrix:** fourteen slots. **Modulation slot selector** picks a
slot; **Modulation source**, **Modulation destination**, and **Modulation
amount** (percent) edit it, with a **Modifier selector** whose input sources
and operation combine or shape modulation signals.

**Voice and master:** Voice mode (Poly / Mono / Unison class modes spoken by
name), Glide, Master Tune (cents), Octave, output level, and the
**BPM counting** switch for tempo-synced LFO behaviour.

**Presets:** 66 curated factory presets converted from the Ambika goldencard
library (plus Operation Sparkel and Operation Sparkel 2 recreations) load
through Rack’s preset menu; a supplementary context-menu loader opens
original Ambika patch/program files (`.PRO`) directly.

## Controls reference (representative)

| Control group | Spoken values |
|---|---|
| Oscillator shape (×2) | algorithm name |
| Tuning (semitones/cents, Master Tune) | semitones / cents |
| Filter cutoff / resonance | Hz / percent-class Q display |
| Envelope times | seconds |
| LFO rate | Hz (or synced beats) |
| Modulation amount | percent |
| Output level | percent |

Full parameter list and design detail: `docs/ColliderSynth-Design.md`.

## Ports

| Port | Type | Notes |
|---|---|---|
| Pitch CV Input, 1 volt per octave, polyphonic | CV in (poly) | per-voice pitch |
| Gate Input, polyphonic | CV in (poly) | per-voice gates |
| Velocity CV Input, polyphonic | CV in (poly) | per-voice velocity |
| Aftertouch CV Input, polyphonic | CV in (poly) | per-voice aftertouch |
| Pitch Bend CV Input | CV in | global bend |
| Wheel CV / Wheel 2 CV Inputs | CV in | modulation wheels |
| Expression CV Input | CV in | expression |
| Clock Input | CV in | BPM counting / synced LFOs |
| Voice 1–6 Outputs | audio out | one per voice |
| Main Output | audio out | stereo mix |

## Building from source

Requirements: [VCV Rack](https://vcvrack.com/) 2.x and the
[Rack SDK](https://vcvrack.com/downloads/) for your platform, plus GNU Make and a
C++11 compiler. This plugin has no extra dependencies.

```
export RACK_DIR=/path/to/Rack-SDK
make            # build plugin.dylib / plugin.dll / plugin.so
make dist       # create dist/ColliderSynth-<version>-<os>-<cpu>.vcvplugin
make install    # build and install into your Rack user plugins folder
```

On Windows, build inside MSYS2 (mingw64 shell) with the Windows Rack SDK.
GitHub Actions builds all four packages (macOS x64 and ARM64, Windows x64,
Linux x64) on every push; pushing a tag such as `v2.0.0` publishes them as a
GitHub Release (the tag must match the version in `plugin.json`).

The `reference/` research copy of the Ambika firmware used during
development is **not** part of this repository or the plugin package.

## Installation

Manual install: unzip the `.vcvplugin` package into Rack’s user plugins folder
(`Documents/Rack2/plugins-mac-arm64/` on macOS ARM64, `plugins-win-x64/` on
Windows, `plugins-lin-x64/` on Linux), then restart Rack. Or use `make install`
when building from source.

## Licence and origins

Collider Synth is free software under the **GNU General Public License v3.0 or
later** (see `LICENSE` and `NOTICE`). It is an independent reimplementation
inspired by the Mutable Instruments Ambika polysynthesizer: oscillator,
filter, envelope, modulation, and preset-format behaviour follows the
open-source Ambika firmware and documentation (GPL-3.0 firmware; CC BY-SA 3.0
hardware documentation) by Emilie Gillet / Mutable Instruments via
https://github.com/pichenettes/ambika. Wavetable and LFO data tables are
generated from that repository’s data and recipes under GPL-3.0 terms. The
analogue filters are digital models. This is not an official Mutable
Instruments product.
