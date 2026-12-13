# Collider Synth Design — Ambika-style Polyphonic Module

Build-ready design for a RackAccess-compatible adaptation of the Mutable Instruments Ambika hybrid polysynth, based on the open-source firmware and documentation at https://github.com/pichenettes/ambika (firmware GPL-3.0; hardware documentation CC BY-SA 3.0) plus owner decisions locked during co-design on 2026-12-11. This module is **not** part of the SGS set and carries the project name Collider Synth. Items labelled **clone decision** are deliberate adaptations where hardware behaviour cannot or should not be copied literally; implement as written.

## 1. Identity, scope, and licensing

- Module spoken name: **Collider Synth**. Plugin slug: `ColliderSynth` (owner-confirmed 2026-12-11). Brand: Warrior Audio Labs (owner-confirmed). Test build file: `ColliderSynth-mac-arm64.vcvplugin`, plain name with no version/build number, placed in the owner's SGS modules test-build location is **not** used for this project — the test-build location for Collider Synth is `/Users/studiomac/Desktop/test builds/mac/vcv rack plugins/Collider Synth` (owner-provided 2026-12-11; not the SGS modules location).
- **Version one scope (locked):** single-part, six-voice polyphonic module with the full Ambika voice architecture. No multi-part splits/layers (use multiple module instances instead), no built-in arpeggiator or step sequencers (use Rack sequencers into the poly inputs), no SD-card library, no MIDI hardware behaviour.
- **Licensing:** firmware-derived algorithms/data are used under GPL-3.0 with attribution to Emilie Gillet / Mutable Instruments in code comments and the plugin manifest description. The package ships the GPL-3.0 licence text. Exact plugin manifest description: "Ambika-style hybrid polysynth — six voices, dual oscillators, modelled analogue filters, modulation matrix, accessible for RackAccess. Based on the open-source Mutable Instruments Ambika firmware (GPL-3.0); not an official Mutable Instruments product." The module must not be presented as an official Mutable Instruments product. Wavetable data is regenerated from the repository's generation recipes rather than copied as binary blobs where practical.

## 2. Panel

- Size: **36HP wide (540 px) × standard Rack height (380 px)**.
- Zones (tab order follows zones top-to-bottom, left-to-right):
  - Left zone x 0–180: Oscillator 1, Oscillator 2, Mixer.
  - Centre zone x 180–360: Filter, Envelope/LFO focused editor, Modulation Matrix focused editor.
  - Right zone x 360–540: Modifiers focused editor, Voice settings.
  - Bottom rows: performance CV inputs and Clock, then Voice 1–6 and Main outputs.
- Grid: each zone uses columns spaced 70 px (left/right zones 2 columns, centre 3 columns) with rows every 24 px starting y=58 (below the titles), assigned row-major in tab order; small knobs are used throughout this dense panel. The implementer verifies with the static bounds check that every widget lies inside 540×380 and no two centres collide.
- Bottom rows: inputs centred at y = 288 and outputs at y = 332, columns x = 40 + 60×i (i = 0…8) left-to-right in tab order; outputs use the first seven columns.
- Screws: standard four corners. SVG (`res/ColliderSynth.svg`, 540×380): title "Collider Synth", subtitle "Hybrid Polyphonic Module", zone labels (Oscillators, Mixer, Filter, Envelopes/LFOs, Modulation, Modifiers, Voice, Inputs, Outputs) and small control labels. All text inside panel; artwork secondary.
- Widget creation order is the §4 tab order, independent of coordinates.

## 3. Architecture summary

Six internal voices. Each voice: Oscillator 1 + Oscillator 2 (36-algorithm families each, §7) combined by the Crossmod operator (Mix/Sync/Ring/XOR/Fold/Bits) → plus Sub-oscillator/Transient generator and Noise at mixer levels → Fuzz overdrive → sample-rate Crush → one of three modelled analogue filter flavours (§9) → VCA. Global (per-module, shared by voices) patch settings: three ADSR envelopes, three part LFOs (shared, tempo-syncable), one voice LFO (per voice, free-running), a fourteen-slot modulation matrix with four modifiers, and Voice allocation settings (Poly/Mono/Duo, Legato, Glide, Spread, Octave, Tune, Volume). Note inputs are polyphonic Rack cables (§6); allocation logic is §11.

## 4. Tab order (creation order, exact)

Oscillator 1: Shape selector, Parameter knob, Range knob, Detune knob.
Oscillator 2: Shape selector, Parameter knob, Range knob, Detune knob.
Mixer: Osc Mix Balance, Crossmod Operator, Crossmod Amount, Sub/Transient Shape, Sub/Transient Level, Noise Level, Fuzz, Crush.
Filter: Filter Type switch, Cutoff knob, Resonance knob, Filter Mode switch, Env 2 to Cutoff amount, LFO 2 to Cutoff amount.
Envelope/LFO editor: Generator selector, Attack, Decay, Sustain, Release, Rate, Waveform, Trigger Mode, Rate Mode.
Modulation Matrix editor: Slot selector, Source selector, Destination selector, Amount knob.
Modifiers editor: Modifier selector, Input 1 selector, Input 2 selector, Operation selector.
Voice: Polyphony Mode switch, Legato switch, Glide knob, Spread knob, Octave knob, Tune knob, Volume knob, Master Tune knob, Clock Counting switch.
Inputs: Pitch CV (poly), Gate (poly), Velocity CV (poly), Aftertouch CV (poly), Pitch Bend CV, Wheel CV, Wheel 2 CV, Expression CV, Clock.
Outputs: Voice 1, Voice 2, Voice 3, Voice 4, Voice 5, Voice 6, Main.

Totals: **48 parameters, 9 inputs, 7 outputs** (64 tab stops).

## 5. Parameters (IDs are build contract)

Tab-order IDs: Osc1 Shape 0, Parameter 1, Range 2, Detune 3; Osc2 Shape 4, Parameter 5, Range 6, Detune 7; Mix Balance 8, Crossmod Operator 9, Crossmod Amount 10, Sub Shape 11, Sub Level 12, Noise Level 13, Fuzz 14, Crush 15; Filter Type 16, Cutoff 17, Resonance 18, Filter Mode 19, Env2 Amount 20, LFO2 Amount 21; Generator Selector 22, Attack 23, Decay 24, Sustain 25, Release 26, Rate 27, Waveform 28, Trigger Mode 29, Rate Mode 30; Slot Selector 31, Mod Source 32, Mod Destination 33, Mod Amount 34; Modifier Selector 35, Modifier In1 36, Modifier In2 37, Modifier Operation 38; Voice Mode 39, Legato 40, Glide 41, Spread 42, Octave 43, Tune 44, Volume 45, Master Tune 46, Clock Counting 47. `PARAMS_LEN = 48`.

| Parameter (pattern) | Widget / range | Default (init patch) | Randomize |
|---|---|---|---|
| Osc shape (×2) | Snap switch, 38 positions (§7) | Osc1 Saw, Osc2 Square | **Off** |
| Osc parameter (×2) | Knob 0…1 (firmware 0–127) | 0 / 32⁄127≈0.25 | On |
| Osc range (×2) | Snap knob −36…+36 semitones | 0 / −12 | On |
| Osc detune (×2) | Knob −50…+50 cents | 0 / +12⁄127×100≈+9 cents (firmware +12) | On |
| Mix balance | Bipolar −1…+1 | −0.5 (firmware 32: centre−31.5/63.5… use raw/127 mapped: (32−63.5)/63.5≈−0.50) | On |
| Crossmod operator | Switch Mix/Sync/Ring/XOR/Fold/Bits | Mix | **Off** |
| Crossmod amount | 0…1 | 31⁄127≈0.24 | On |
| Sub shape | Snap switch, 11 positions (§7) | Square −1 oct | **Off** |
| Sub level / Noise level / Fuzz / Crush | 0…1 each | 0 | On |
| Filter type | Switch SMR4-style Ladder / 4P-style OTA / SVF Multimode | SMR4-style | **Off** |
| Cutoff | Log normalised→10 Hz–20 kHz (firmware 96) | ≈3.4 kHz via §9 mapping | On |
| Resonance | 0…1 | 0 | On |
| Filter mode | Switch Low-pass/Band-pass/High-pass/Notch (SVF only, §9) | Low-pass | **Off** |
| Env2→Cutoff / LFO2→Cutoff amounts | Bipolar −1…+1 | +24⁄63≈+0.38 / 0 | On |
| Generator selector | Snap switch Env1,Env2,Env3,LFO1,LFO2,LFO3,Voice LFO | Env 1 | **Off** |
| Attack/Decay/Release (editor) | Log normalised→1 ms–66 s | §8 init values | On |
| Sustain (editor) | 0…1 | per §8 | On |
| Rate (editor) | Normalised; Free=Hz log 0.06–100, Synced=division steps (§10) | per §8 | On |
| Waveform (editor) | Snap switch LFO shapes (§8) | Triangle | **Off** |
| Trigger mode (editor) | Switch Free / Env→LFO reset / LFO→Env retrigger | Free | **Off** |
| Rate mode (editor) | Switch Free / Synced (part LFOs only) | Free | **Off** |
| Slot selector | Snap 1–14, custom quantity speaks full routing (§11) | 1 | **Off** |
| Mod source / destination | Snap switches (§11 lists) | Slot defaults §11 | **Off** |
| Mod amount | Bipolar int −64…+63 (knob −1…+1 scaled) | Slot defaults §11 | On |
| Modifier selector / In1 / In2 / Operation | Snap switches (§11) | 1 / LFO1 / LFO2 / Off | **Off** |
| Voice mode | Switch Poly / Mono unison / Duo | Poly | **Off** |
| Legato | Switch Off/On (Mono only) | Off | **Off** |
| Glide | Knob 0…1 mapped to 0–2 s by square law (seconds = 2×knob², 0 = off) (Mono only) | 0 | On |
| Spread | 0…50 cents per voice step | 0 | On |
| Octave | Snap −5…+5 | 0 | **Off** |
| Tune / Master Tune | −100…+100 cents | 0 | On |
| Clock counting | Switch Pulse counting / BPM counting | Pulse counting | **Off** |
| Volume | 0…1 (firmware 120/127≈0.94) | 0.94 | On |

Names are explicit per parameter following the patterns above (for example "Oscillator 1 shape", "Crossmod operator", "Envelope 2 to filter cutoff amount" is **not** used — the dedicated amounts are named exactly "Filter envelope 2 amount" and "Filter LFO 2 amount" in the editor fields; the routing itself is additionally labelled in the matrix slot display, §11).

## 6. Ports (IDs are build contract)

Inputs: Pitch CV (poly) 0, Gate (poly) 1, Velocity CV (poly) 2, Aftertouch CV (poly) 3, Pitch Bend CV 4, Wheel CV 5, Wheel 2 CV 6, Expression CV 7, Clock 8. `INPUTS_LEN = 9`.
Outputs: Voice 1–6 = 0–5, Main = 6. `OUTPUTS_LEN = 7`.

Names (exact): "Pitch CV input, 1 volt per octave, polyphonic", "Gate input, polyphonic", "Velocity CV input, polyphonic", "Aftertouch CV input, polyphonic", "Pitch bend CV input", "Wheel CV input", "Wheel 2 CV input", "Expression CV input", "Clock input", "Voice 1 output" … "Voice 6 output", "Main output".
Polyphony handling: `getChannels()` on Pitch/Gate/Velocity/Aftertouch; channels beyond 16 are ignored; a channel's note number = `round(pitchVolts×12) + 60` (0 V = C4, MIDI 60) plus Octave/Tune/Master Tune at allocation time. Velocity = clamp(velocityCv/10,0,1) per channel (1.0 when Velocity CV is unpatched). Aftertouch likewise per channel (0 when unpatched).

## 7. Oscillators (locked full scope)

Each oscillator: phase-accumulated digital oscillator at audio rate. Pitch (semitones) = noteSemis + Range + Detune/100 + modulation-matrix pitch contributions (§11). Shape selector positions (spoken names): None, Saw, Square, Triangle, Sine, CZ Saw, CZ Saw LP, CZ Saw PK, CZ Saw BP, CZ Saw HP, CZ Pulse LP, CZ Pulse PK, CZ Pulse BP, CZ Pulse HP, CZ Triangle LP, Quad Saw Pad, FM, 8-Bitland, Dirty PWM, Filtered Noise, Vowel, Wavetable 1–16, Wavequence (38 positions). The Parameter knob is the per-family morph control exactly as the manual describes (waveshape amount, pulse width, CZ brightness, wavetable scan, FM index, vowel sweep, filtered-noise cutoff, etc.).

Implementation approach (build contract):

- Basic families (Saw/Square/Triangle/Sine): band-limited phase oscillators (PolyBLEP saw/square; triangle naive is acceptable as in the firmware's band-limited tables). Parameter behaviours per the manual (saw waveshape shift, square pulse width, triangle bottom clipping) implemented as documented morphs.
- CZ families: phase-distortion synthesis recreating the Casio CZ-style filtered sweeps named in the manual (saw/pulse sources through phase-distortion brightness), parameter = brightness. Exact CZ curves are clone choices documented in code.
- Quad Saw Pad: four detuned sawtooths summed, parameter = detune spread (naive saws as in the firmware).
- FM: two-operator phase/frequency modulation, parameter = index; Range controls modulator ratio context per the manual (modulator pitch follows range setting relative to carrier as in firmware behaviour documented in code comments).
- 8-Bitland: bitwise operations on saw phase/amplitude per the firmware algorithm reimplemented in modern types.
- Dirty PWM: naive square with parameter pulse width (aliasing intentional).
- Filtered Noise: white noise through a one-pole filter whose coefficient the parameter sweeps from high-pass through flat to low-pass (manual: 0–63 adds HF, 63–127 removes LF in firmware units; clone maps parameter 0.5 = flat).
- Vowel: three-formant synthesiser in the spirit of the included Cantarino variant — three resonant oscillators/noise excitation whose gains the parameter sweeps across fourteen vowels and two consonants (clone formant table documented in code).
- Wavetable 1–16: 256-sample single-cycle tables regenerated by porting the repository's `waveforms.py` recipes (including sampled-source tables as generated data under GPL terms, with dither/scale steps replaced by float equivalents), parameter = scan position with linear interpolation between adjacent waves, exactly as documented.
- Wavequence: all bank waves addressable as one scanned sequence; parameter scans the combined memory.

Sub-oscillator/Transient generator (mixer group, level + shape): Selector labels in order: Square −1 octave, Triangle −1 octave, Pulse −1 octave, Square −2 octaves, Triangle −2 octaves, Pulse −2 octaves, Click, Glitch, Blow, Metallic, Pop. The first six track Oscillator 1 at −1/−2 octaves (firmware shapes sq1/tr1/pl1/sq2/tr2/pl2); the last five are transient generators fired on note trigger (reimplementations of the firmware `sub_oscillator.h`/`transient_generator.h` behaviours in code). It replaces, never combines with, the sub-oscillator per shape selection as documented.

Crossmod operators (Osc1/Osc2 combine): Mix (weighted sum by Mix Balance), Sync (Osc2 phase resets to Osc1 phase each Osc1 cycle, then mixes), Ring (mix plus ring product blended by Amount), XOR (bitwise-style XOR of quantised oscillator samples blended by Amount — clone implementation via sign/level XOR documented in code, as float audio has no bits), Fold (mix through foldback waveshaper, Amount = fold drive), Bits (mix through bit-depth reduction, Amount = quantization depth).

## 8. Envelopes and LFOs (locked scope)

Seven generators share the focused editor (§5). Stored per-generator data in JSON: attack, decay, sustain, release (Envelopes 1–3), rate, waveform, trigger mode, rate mode (LFOs 1–3 are part LFOs; generator 7 is the per-voice LFO with only rate/waveform applying).

- **Envelope times:** editor knobs are logarithmic 1 ms–66 s (firmware range) speaking effective ms/s. Firmware init values (attack 0, decay 40, sustain 20/0/100, release 60/40/40 in 0–127 units) translate through `t = 0.001 × 66000^(v/127)`: Env1 ≈1 ms/33 ms/0.16/190 ms, Env2 ≈1 ms/33 ms/0/190 ms, Env3 ≈1 ms/33 ms/0.79/33 ms. Clone mapping documented; exact firmware curve tables need not be copied.
- **LFO waveforms:** Triangle, Square, Sample & Hold (new random value at each cycle start), Ramp ascending, and Wavetable LFO 1–16 (sixteen generated single-cycle shapes from the SGS 300 Modern/Buchla recipe families, normalised bipolar, clone choice documented in code).
- **LFO rates:** Free mode logarithmic 0.06–100 Hz. Synced mode (part LFOs only): fifteen divisions from 1/1 to 1/96 as beat fractions [4,3,2,6/4…] — clone table: whole=4 beats, dotted half=3, half=2, dotted quarter=1.5, quarter=1, dotted eighth=0.75, eighth=0.5, eighth triplet=1/3, 16th=0.25, 16th triplet=1/6, 32nd=0.125, 32nd triplet=1/12, 64th=0.0625, 64th triplet=1/24, 1/96≈0.0417 beats per cycle. Rate knob is stepped in Synced mode (snap), continuous in Free; its quantity speaks Hz or the division name accordingly, including effective tempo behaviour in BPM counting (§10).
- **Trigger modes (part LFOs):** Free (phase continuous), Env→LFO (phase resets on each note trigger), LFO→Env (corresponding envelope retriggers at each LFO cycle end; LFO1→Env1, LFO2→Env2, LFO3→Env3). Voice LFO always Free.
- **Inapplicable editor fields:** when an Envelope generator is selected, the Rate, Waveform, Trigger Mode, and Rate Mode editor quantities speak "Not applicable"; when an LFO generator is selected, Attack, Decay, Sustain, and Release speak "Not applicable"; Trigger Mode and Rate Mode additionally speak "Not applicable" for the Voice LFO. Stored per-generator values are retained and apply again when a generator they belong to is reselected.

## 9. Filters (locked models)

One global Filter Type switch applying to all voices:

- **SMR4-style Ladder:** four-pole ladder (ZDF-style one-pole integrators with feedback), resonance feedback k = 4×resonance (self-oscillation at maximum), soft saturation per stage. Low-pass only (Filter Mode switch inactive, as on hardware SMR4 cards).
- **4P-style OTA:** four cascaded one-pole OTA-like stages with global feedback, stronger saturation, low-pass only.
- **SVF Multimode:** Chamberlin state-variable filter; Filter Mode switch selects Low-pass/Band-pass/High-pass/Notch outputs.

Cutoff knob: logarithmic 10 Hz–20 kHz. Resonance knob 0–1 mapping per flavour (ladder/OTA feedback, SVF Q 0.5–20 log). Hardwired routings are **not** hidden: Env 2→Cutoff and LFO 2→Cutoff are the named amount parameters of §5 (default Env2 +0.38, LFO2 0), and keyboard tracking is a matrix Note→Cutoff route defaulting to full tracking via the default slot configuration (§11) rather than a secret connection — except the firmware's base 1:1 pitch-to-cutoff tracking offset in voice rendering, which the clone reproduces as part of the default Note→Cutoff slot at amount 63 (see §11) so it remains visible and editable.

## 10. Clock and LFO sync (locked)

One Clock Input (beat pulses). A dedicated **Clock Counting switch** (Pulse counting default / BPM counting) sits in the Voice group directly after Master Tune (§§4–5). **Pulse counting** (default): each clock edge advances synced part-LFO phases by `1/beatsPerCycle` cycles at the edge, holding phase between pulses — tempo follows the clock automatically and no measurement exists. **BPM counting:** the module runs the suite BPM tracker (valid range 30–300 BPM; a measurement stays valid while its age is ≤2× the last interval; a long gap discards it and the next edge re-measures; unpatching Clock clears it immediately) and synced LFO phases advance continuously at `measuredBpm/60/beatsPerCycle` Hz, pausing while the measurement is invalid. The tracker is internal only — **no BPM readout or status field is provided** (owner-decided 2026-12-11). The tracker feeds no other timing on this module (there is no internal sequencer).

## 11. Modulation matrix and modifiers (locked, with clear labelling)

Fourteen slots, each `{source, destination, amount}` stored in JSON. Focused Slot editor (§5) plus a Slot selector quantity that speaks the full routing: "Slot N: <Source> to <Destination>, amount <value>" using the label lists below (slot 14 additionally appends " (scaled by Wheel)"). Dedicated hardwired amounts (Env2/LFO2→Cutoff, §9) are separate named parameters, never hidden matrix slots.

**Sources (index order for selectors):** Env 1, Env 2, Env 3, LFO 1, LFO 2, LFO 3, LFO 4 (voice), Mod 1, Mod 2, Mod 3, Mod 4, Velocity, Aftertouch, Pitch Bend, Wheel, Wheel 2, Expression, Note, Gate, Noise, Random, Constant 256, Constant 128, Constant 64, Constant 32, Constant 16, Constant 8, Constant 4. (Sequencer/Arp sources are removed entirely by owner decision — not present, not silent placeholders.)
Source normalisation: Envelopes 0–1; LFOs/modifiers bipolar −1–1 (modifiers §11 below); Velocity 0–1; Aftertouch 0–1; Pitch Bend −1–1 (CV/10 clamped); Wheel 0–1 (CV/10 clamped 0–1); Wheel 2 −1–1; Expression 0–1; Note bipolar (semis from C4 ÷48 clamped); Gate per-voice 0/1 held; Noise white sample-and-held at 1 kHz, −1–1; Random bipolar −1–1 redrawn per note trigger; Constants 1, 0.5, 0.25, 0.125, 0.0625, 0.03125, 0.015625.

**Destinations:** Osc 1 Parameter, Osc 2 Parameter, Osc 1 Pitch, Osc 2 Pitch, Osc 1+2 Coarse, Osc 1+2 Fine, Mix Balance, Crossmod Amount, Noise Level, Sub Level, Fuzz, Crush, Filter Cutoff, Filter Resonance, Envelope Attack, Envelope Decay, Envelope Release, Voice LFO Rate, VCA. (19 destinations; envelope destinations apply to all three envelopes' segment times as multipliers `2^(contrib×3)` clamped to the 1 ms–66 s editor ranges; Voice LFO Rate multiplier likewise.)

**Amounts:** editor knob −1…+1 speaking percent, stored as firmware-style int −64…+63 (`round(amount×63)`). Contribution = source × amount/63, scaled per destination in §11's destination ranges: Osc Parameter ±0.5 (0–1 param space); Osc Pitch/Coarse ±24 semitones; Fine ±1 semitone; Mix Balance/Crossmod/Noise/Sub/Fuzz/Crush ±1 clamp to their 0–1/bipolar ranges; Cutoff ×2^(contrib×4 octaves); Resonance ±0.5 clamp 0–1; VCA additive clamp 0–1 (Env 3 default slot amount 63 → full envelope at the VCA).

**Default slots (firmware init patch, amounts translated /63):**
1. Env 1 → Osc 1 Parameter, 0
2. Env 1 → Osc 2 Parameter, 0
3. LFO 1 → Osc 1 Pitch, 0
4. LFO 1 → Osc 2 Pitch, 0
5. LFO 2 → Osc 1 Parameter, 0
6. LFO 2 → Osc 2 Parameter, 0
7. LFO 3 → Mix Balance, 0
8. LFO 4 (voice) → Filter Cutoff, 0
9. Note → Filter Cutoff, amount 63 (firmware slot 9 was a sequencer source, removed by owner decision; this slot carries the keyboard tracking — see resolution below)
10. Gate → VCA, amount 0 (firmware slot 10 was a sequencer source, removed by owner decision — see resolution below)
11. Env 3 → VCA, amount 63 (full)
12. Velocity → VCA, amount 16 (≈25%)
13. Pitch Bend → Osc 1+2 Coarse, amount 5 (≈2 semitones at full bend with the §11 scaling; firmware used amount 32 with different coarse scaling — the clone amount is documented in code)
14. LFO 4 → Osc 1+2 Coarse, amount 16, **scaled by Wheel** (firmware quirk retained and labelled in the slot display: "Slot 14 … (scaled by Wheel)").

**Slot 9/10 resolution (clone decision, recorded):** because sequencer sources are removed entirely, slots 9 and 10 default to Note→Filter Cutoff (amount 63, the keyboard tracking) and Gate→VCA (amount 0) respectively, so no slot silently references a removed source and the tracking route is visible and editable. All other default slots follow the firmware init patch amounts translated /63.

**Modifiers (4):** each `{in1Source, in2Source, operation}` over the same source list; operations Off, Sum, Product, Attenuate (bipolar-ised in1 × in2), Maximum, Minimum, XOR (sign XOR returning ±1 by sign combination mapped back to −1/0/1 clone rule documented in code), Greater-or-equal (full value if in1≥in2 else 0), Less-or-equal, Quantize (in1 quantised to in2's level count), Lag (one-pole smoothing of in1 with coefficient from in2, per-voice state). Defaults: Mod1 = LFO1+LFO2 Op Sum? Firmware init modifiers are (LFO1,LFO2,Off), (LFO2,LFO3,Off), (LFO3,Seq1,Off), (Seq1,Seq2,Off) — with sequencer sources removed, clone defaults are Mod1 LFO1/LFO2 Off, Mod2 LFO2/LFO3 Off, Mod3 LFO3/Constant 128 Off, Mod4 Constant 128/Constant 64 Off (operations Off, so inert until edited).

## 12. Voice allocation and performance (locked)

- **Poly:** gate rising on a channel allocates the next free voice in round-robin order (voice 1→6 wrap); if none free, steal the voice whose release began longest ago (or oldest triggered if none releasing). Gate falling releases that channel's voice (envelopes to release stage; voice becomes stealable immediately but sounds through release). Channel→voice map is size 16.
- **Mono unison:** latest held note wins; all six voices play it with Spread detune offsets `(voice−2.5)×spreadCents`. Legato Off: each new note retriggers envelopes (and LFO resets per trigger modes) and applies Glide. Legato On: overlapping notes do not retrigger envelopes and Glide applies; non-overlapping notes retrigger without glide, per the manual.
- **Duo:** two voices per note (pairs 1–2, 3–4, 5–6 rotating), Spread detunes within the pair, maximum three notes.
- **Glide:** portamento time 0–2 s from the normalised knob by square law (glideSeconds = 2×knob², knob 0 = off) applied to oscillator pitch in Mono mode only, exponential approach per voice (shared rate, per-voice phase state is pitch-side only).
- **Octave/Tune/Master Tune:** added semitones/cents at allocation (note semis snapshot per voice at trigger; later knob moves do not retune held notes except Master Tune, which is global and applies live — clone choice documented in code).
- **Volume:** scales the VCA control signal before the multiply (firmware behaviour), clamp 0–1.
- Voice outputs are the internal voice slots (post-filter/VCA per voice, before Main summing). Main = clamp(sum of voice outputs, ±10 V) (no soft limiter on this module).

## 13. Defaults, Reset, Randomize (locked)

- New instance = firmware init patch translated: Osc1 Saw/0/0/0, Osc2 Square/param 32⁄127/range −12/detune ≈+9 cents, Mix Balance ≈−0.50, Crossmod Mix amount 31⁄127≈0.24 (inert in Mix), Sub Square1 level 0, Noise/Fuzz/Crush 0, Filter SMR4-style/Cutoff from firmware 96 via §9 mapping/Resonance 0/Mode LP/Env2 amount +24⁄63≈+0.38/LFO2 0, generators per §8 init translations, matrix/modifiers per §11, Voice Poly/legato off/glide 0/spread 0/octave 0/tune 0/volume 120⁄127, Master Tune 0, Clock Counting Pulse counting.
- `onReset`: Rack restores parameter defaults; module additionally restores stored matrix/modifier defaults (§11), clears all voice/envelope/LFO/sequencer-clock states, and silences outputs next sample.
- Randomize: continuous knobs (parameters, ranges as continuous −36…+36, detune, amounts, cutoff/resonance, envelope times, rates in Free mode, glide/spread/tune/volume) randomize; all selector switches (shapes, operators, filter type/mode, generator/slot/modifier selectors, sources/destinations, voice mode, trigger/rate modes, clock counting) and the Octave snap knob have `randomizeEnabled=false`. Matrix slot amounts randomize as continuous editor parameters only for the selected slot (suite focused-editor behaviour).

## 14. Presets and Ambika file support (locked approach)

- **Factory presets (primary, locked):** ordinary Rack `.vcvpreset` files shipped in `presets/ColliderSynth/`, generated offline by a conversion script (kept in the project root as `tools/convert_ambika_presets.py` at build time) from the repository's goldencard program library (`controller/data/goldencard/PROGRAM/...`, 486 `.PRO` files). The converter emits all parseable programs into a staging folder and validation reports any field-mapping failures; the shipped set (targeting 48–96 presets organised in bank subfolders) is selected by the implementer with the owner at build review. Each factory preset stores the full parameter set plus matrix/modifier JSON data, with Filter Type set to the SMR4-style flavour (the goldencard's assumed card) unless the program's second filter set differs materially, in which case the SVF set is used and Filter Type set to SVF Multimode (documented in the converter's manifest).
- **Original file loader (supplementary):** module context-menu items "Load Ambika patch file…" and "Load Ambika program file…" using Rack's osdialog file picker; parser validates exact sizes (112-byte raw `.PAT`; 256-byte `.PRO` RIFF/MBKS container whose two `obj ` chunks carry a 4-byte header followed by the 112-byte Patch and the 84-byte PartData), maps fields per `common/patch.h` and `controller/part.h` layouts (part/sequencer sections of `.PRO` beyond the patch are read and ignored except volume/mode/legato/glide/octave/tune/spread when the layout provides them), applies inside a `history::ModuleChange` action named "load Ambika preset". `.MUL` multi files are rejected with the menu action doing nothing (single-part module) — the manual text states this. Invalid/truncated files are ignored without altering current settings.
- **YouTube preset research (completed 2026-12-11):** the owner's link is "Mutable Instruments Ambika Test 2" by Laurentide SynthWorks (398 s, 19,410 views at research time). Description states the setup exactly: 3 of 6 4P voice cards complete, split into 2 parts — part 1 a 2-voice polysynth, part 2 one voice arpeggiated by a MIDIpal — plus a Moog Little Phatty (internal arpeggiator slowed) added for the demo, with bitcrushing brought into the poly part at 4:10 ("check it at 4:10, I bring in some bitcrushing to the poly part. Very cool!"). No patch names or parameter settings are published in the description, and web searches found no settings transcription. Spectral analysis of the downloaded audio (ffmpeg spectrograms) confirms a denser, brighter, broadband section from ~4:00 onward consistent with the bitcrush being raised on the poly part. Recreation plan (owner clarification, 2026-12-11: the target is the sound running through the whole video, not only the 4:10 crush section): ship two related factory presets with owner-provided names — **Operation Sparkel** (the overall recreation of the demo's 4P poly character: Filter Type 4P-style OTA, basic oscillator mix, moderate cutoff/resonance with Env 2→cutoff, sparse init-style patch) and **Operation Sparkel 2** (a crushed variant of the same patch with Crush raised to a moderate-high value for the 4:10 section) — both explicitly labelled as recreations, with final tuning against the video done by the owner at test time. Exact original settings are not recoverable from the video alone; this is recorded honestly rather than presented as a transcription. The Moog Little Phatty layer heard in the video is not part of the Ambika preset and is not recreated.

## 15. Package file structure and verification (build contract)

```
Collider Synth/
  README.md
  docs/ColliderSynth-Design.md        (this file)
  Makefile
  plugin.json                         (slug ColliderSynth, name "Collider Synth", GPL-3.0-or-later, brand Warrior Audio Labs)
  LICENSE                             (GPL-3.0 text)
  src/plugin.cpp, src/plugin.hpp
  src/ColliderSynth.cpp               (module + widget per §§2–13)
  src/Oscillators.hpp                 (Rack-free oscillator algorithms incl. sub/transient generators)
  src/WavetableData.hpp               (generated wavetable bank, tools/gen_wavetable_data.py)
  src/LfoData.hpp                     (generated wavetable-LFO shapes, tools/gen_lfo_data.py)
  src/Filters.hpp                     (Rack-free ladder/OTA/SVF models)
  src/VoiceEngine.hpp                 (Rack-free envelopes, LFOs, sync divisions, BPM tracker)
  src/AmbikaPresetLoader.hpp          (Rack-free .PAT/.PRO parser to a plain settings struct)
  res/ColliderSynth.svg               (540×380 panel per §2)
  presets/ColliderSynth/**.vcvpreset  (curated converted factory set, §14)
  tools/convert_ambika_presets.py     (offline goldencard converter + validator, not shipped in the plugin zip root)
```

Per the workspace Build Checklist equivalent for this project (design §15 of the SGS checklist applies by analogy), plus Collider-specific tests (standalone harnesses):

1. Oscillators: every shape family produces finite output; basic waves measure at the requested pitch ±1%; wavetable scan endpoints match table first/last waves; CZ/FM/vowel smoke tests (finite, non-silent, parameter changes timbre by spectral centroid movement).
2. Crossmod: Mix/Sync/Ring/Xor/Fold/Bits each produce finite output and the Ring/Fold/Bits Amount parameters audibly (measurably) change the spectrum/output.
3. Filters: each flavour's response peaks/rolls off at the set cutoff (±10% measured −3 dB point for LP), resonance increases peak, SVF modes measure LP/BP/HP/Notch correctly, no self-oscillation blow-up at resonance 100% (bounded output with zero input after excitation decays or sustains finitely).
4. Envelopes/LFOs: ADSR segment timing at representative settings; part LFO sync divisions measure period within 1% at a fixed clock; voice LFO phases differ per voice after staggered triggers.
5. Mod matrix: default slot 11 (Env3→VCA) gates sound with an envelope; slot 14 Wheel scaling verified (amount 0 at wheel 0); modifiers Sum/Product/Quantize/Lag spot-checked numerically.
6. Voices: six-note chord allocates voices 1–6 in order; seventh note steals voice 1 (oldest); Mono unison detunes measure Spread steps; Duo allocates pairs.
7. Preset conversion: converter parses all 486 goldencard `.PRO` files with zero unmapped-field errors (report attached to build checkpoint), generated presets validate as JSON with the module's parameter count; loader rejects wrong-size files without changing state (harness-level parser tests).
8. Static: 48 params / 9 inputs / 7 outputs once each in §4 order; no duplicate names; widgets inside 540×380.
9. Compile clean + `-Wall -Wextra` syntax clean. Owner VoiceOver/ear test at build-cycle end, including filter-flavour judgement and the YouTube preset recreation (§14).

## 16. Clone decisions and deviations summary

- Analogue filters modelled digitally in three flavours (§9); exact circuit behaviour, saturation, and self-oscillation tuning are approximations.
- Single-part scope: no parts, key splits, MIDI channels, SD library, arpeggiator, or step sequencers (§1); sequencer/arp modulation sources removed from the matrix lists entirely (§11).
- Performance sources become CV inputs (§6); velocity/aftertouch are polyphonic CV clone additions.
- Oscillator algorithms reimplemented at audio rate from the firmware as specification; wavetables regenerated from repository recipes (§7); FM/XOR/Quantize/Lag details are documented clone formalisations where float audio has no direct bitwise equivalent.
- Preset support is factory Rack presets plus a supplementary original-file loader (§14); `.MUL` multis are not loaded in version one.

## 17. Acceptance criteria

Complete when implemented exactly as above, the checklist/verification gates pass (including §15 harnesses and the preset-conversion validation report), packaging/installation is hash-verified in the owner-confirmed test-build location on go-ahead, and the plain-English completion report is delivered with owner runtime testing pending at build-cycle end.
