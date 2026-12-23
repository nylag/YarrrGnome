# Yarrr Gnome

A polyphonic VST3 synthesizer built on the Steinberg VST3 SDK 3.8.1 (MIT). Its oscillator is the **averaged sum of two independent morphable waveform generators** (`Yard 1` and `Yard 2` in the UI), with per-generator discrete shape endpoints (including a hand-drawn **Custom** waveform), continuous Morph, Start Phase, a per-generator Blank gap, and a Yard 1/2 Balance knob.

Yarrr Gnome is an independent fork of Yard Gnomes (itself a fork of DualMorph) with its own processor/controller FUIDs and its own `'YRGN'` v2 state format (DualMorph, Granny's Yard Gnome, and Yard Gnomes presets are intentionally not compatible).

## Oscillator design

- **Yard 1** and **Yard 2** (the two waveform generators) each have `Start Shape` and `End Shape` chosen from **Sine, Triangle, Saw, Square, Reverse Saw, Super Saw, and Custom**, plus a continuous `Morph` (0–100%) that crossfades between them.
- **Reverse Saw** is the band-limited saw spectrum with the ramp direction reversed.
- **Super Saw** is a static, bright stacked-saw wavetable (seven detuned-style saw voices with fixed phase offsets baked into one band-limited cycle). It morphs, phase-offsets, and blanks like any other shape; use **Unison + Spread** for animated detune movement.
- **Custom** is a seventh shape, selectable for either generator's Start and End shape. Each generator has its own independent drawable single cycle (512 samples):
  - An inline **pencil sub-editor** in each generator panel draws amplitude against phase. Click-drag paints the waveform; fast drags are linearly interpolated between sample positions so the stroke stays continuous. Edits commit on mouse-up.
  - **Reset** (or right-click in the pencil) returns that generator's custom wave to a pure sine.
  - Both custom waves default to sine, so selecting Custom before drawing behaves like Sine.
  - The band-limited mip tables are rebuilt from the drawn cycle's Fourier coefficients using the same harmonic budget and taper as the built-in shapes (DC omitted).
  - LFO shapes remain the four built-in shapes (Sine, Triangle, Saw, Square).
- **Yard 1/2 Balance** (0–100%, default 50%) blends the two generators with linear weights that always sum to 1: `balance * Yard 1 + (1 - balance) * Yard 2`. At center the output is the exact 50/50 average (strictly `(A + B) / 2`, no equal-power √2 boost, so identical sines never clip).
- **Blank** (per generator, 0–100%, default 0%): each generator plays one full waveform cycle, then outputs silence for `blank × wave-length` time, then repeats. `0%` is continuous (unchanged), `100%` gives one cycle on / one cycle silent, so the repeat rate slows to `freq / (1 + blank)` while the played wave stays one normal cycle. The edge is a hard cut. Blanking is applied per generator after morph and before Balance, and each generator has its own cycle clock so A and B may drift apart when their gaps differ.
- **Start Phase** (0–360°) is applied to each generator at note-on and sets where in the waveform each cycle begins. Two identical sines with A at 0° and B at 180° cancel exactly. Changing the phase knob while a note is sounding does not shift the already-running voice.
- The composite waveform is evaluated **per sample** from band-limited additive wavetables so that LFOs can directly modulate Yard 1 Morph, Yard 2 Morph, and Balance.
- Wavetable bank: 7 shapes (6 built-in + a per-generator custom cycle snapshot) × 10 octave-spaced mip levels × 2048 samples, up to 256 harmonics, cosine taper on the top 20% of each mip's harmonic budget, and crossfaded mip selection with a 0.45×Nyquist guard to avoid aliasing at high pitches.

## Synth features

- 12-voice polyphony with voice stealing, note-ID tuning support, and 1–4 voice unison with detune/spread.
- Coarse (±24 st) and Fine (±100 ct) tuning; modulation wheel scales LFO depth; pitch bend (±2 st).
- Amp ADSR and dedicated filter ADSR.
- TPT state-variable filter (low-pass, high-pass, band-pass) with cutoff, resonance, envelope amount, key tracking, and velocity-to-cutoff.
- **Key Tracking Invert** toggle (`KEY TRACKING INVERT` in the Filter panel): off keeps normal ascending key tracking (`+keyTrack * (note - 60) / 12` octaves); on flips it so higher notes lower the cutoff and lower notes raise it. The Key Trk knob remains the tracking amount.
- Two LFOs (Sine, Triangle, Saw, Square; free Hz or tempo-synced) with an explicit routing legend in each LFO panel. Knobs are labeled `Rate`, `To Pitch` (oscillator pitch), `To Filter` (filter cutoff), `To Amp` (amp level), `To Morph 1`, `To Morph 2` (generator morph), and `To Balance` (Yard 1/2 mix). The Mod Wheel scales all LFO depths.
- Velocity-to-amp, **Master** vertical fader, stereo peak-hold **VU meter** (L/R bars with peak hold and decay, dB scale), sample-accurate event/parameter timeline, 32- and 64-bit float processing, `'YRGN'` v2 state persistence.

## UI layout

The custom 1000×772 VSTGUI panel is arranged in a three-column grid under a live waveform preview scope and above a footer credit line:

- **Row 1:** `YARD 1` | `OSCILLATOR / MIX` | `YARD 2` — each yard has its 8-gnome group at the top, then its own output scope, the shape rows (including `Custom`), Morph / Start Phase / Blank knobs, and its own inline pencil editor with a Reset button. The middle box is untitled so the angry output gnome can fill it as a background, with the horizontal `1 / 2 Balance` fader (its handle is a little hamster) across the top and the pitch/unison knobs along the bottom edge. The `JUMP` / `SCURRY` / `CAT` buttons live in their own small pane between that box and the amp envelope.
- **Row 2:** `LFO 1` | `AMP ENVELOPE` | `LFO 2` — each LFO has shape/sync buttons, the seven labeled destination knobs, and the routing legend covering osc pitch, filter cutoff, amp level, generator morph, Yard 1/2 mix, and Mod Wheel depth scaling.
- **Row 3:** `CAT` (the filter stage, titled to match the `CAT` randomize button, with `KEY TRACKING INVERT`) | `OUTPUT`.

The preview scope at the top shows the composite Yard 1 + Yard 2 average plus individual `YARD 1` and `YARD 2` traces, and reflects any drawn custom waveform.

### Gnome groups

- **Yard 1 gnome group** and **Yard 2 gnome group**: two rows of 8 small gnomes inside the yard boxes, each row above its scope and driven by that generator's output peak. Louder output reaches further across the row and hops higher and faster. Yard 1 gnomes wear red hats, Yard 2 gnomes blue hats.

### Randomize buttons (bottom of `OSCILLATOR / MIX`)

- **`JUMP`**: randomizes both generators at once. Each generator gets a freshly generated random drawable Custom cycle (a small random harmonic stack, DC-removed and peak-normalized), a random Morph, Start Phase and Blank gap, and its Start Shape set to `Custom` with a random built-in End Shape so the new wave is audible through the morph.
- **`SCURRY`**: randomizes all LFO 1 and LFO 2 parameters (rate, shape, tempo sync, and every destination depth).
- **`CAT`**: randomizes the filter section (type, cutoff, resonance, env amount, key tracking + invert, filter ADSR, velocity-to-cutoff).

A footer line at the very bottom reads: *YARRR GNOME alpha 0.1 by Rylan White - allhousemusic.com*.

## Output stage

Signal order at the end of the chain: `mix * Master` → gentle soft-knee guard above unity → **Output Wave Shaper** → **Output Hard Limit** (switchable) → final output. The VU meter, output oscilloscope, and gnome eyes all read the final post-limiter output.

- **Output Drive** (knob labeled `RAGE`; 0-100%, default 0%) and **Output Shape** (`Soft` / `Hard` / `Fold`, default `Soft`) add an end-of-chain wave shaper. At 0% drive the output is bit-identical to the unshaped signal, and the selected shape has no effect. Above 0% the driven gain is `g = 1 + 9 * drive`:
  - `Soft`: `tanh(g * x) / tanh(g)` — smooth saturation.
  - `Hard`: `clamp(g * x, -1, 1)` — hard clip.
  - `Fold`: `sin(g * x * pi / 2)` — wave folding.
  - The driven result is crossfaded from the clean signal by the drive amount: `out = (1 - drive) * x + drive * shaped(x)`.
- **Output Hard Limit** (`HARD LIMIT` toggle in the `OUTPUT` panel; discrete Off / On, default **Off**): when On, the final post-shaper stereo output is brickwall-clamped with `clamp(out, -1, +1)` per sample. When Off, the output path is unchanged.
- **Output oscilloscope**: a real-time scope in the `OUTPUT` panel beside the master fader and VU meter shows the final post-master, post-shaper, post-limiter output as a triggered mono `(L + R) / 2` trace. The processor downsamples the output 4:1, sends 256-sample frames to the controller via the `OutputScope` message (display-only, no parameters or state), and the editor redraws on its idle timer.
- **Gnome mascot**: the procedural gnome filling the `OSCILLATOR / MIX` box as a background glows brighter red and hops higher and faster as the final output peak gets louder, decaying smoothly when the output quiets. Its anger is the louder of the output peak (mapped over -36..0 dBFS) and the `RAGE` knob, so turning RAGE up always winds it up. Above 45% anger it starts to explode (shaking with radial sparks), from 70% it pulls out an axe, at 90%+ it is fully smashing a small pile of bricks, and at maximum gain its eyes turn green. The brick pile slides from the left to the right edge with the `1 / 2 Balance`, and the axe swings from the matching hand (straight down at center).
- **Per-generator scopes**: the scope at the top of each generator panel shows that generator's post-blank, post-amp output (summed across voices, before Balance, filter and master). Like the master scope, the processor downsamples 4:1 and sends 256-sample frames to the controller (`GenScope` message with the generator index; display-only, no parameters or state). Each yard's gnome group in the yard box is driven from the same per-generator frames.

Mapped MIDI controllers: CC 1 (Mod Wheel) → `Mod Wheel (LFO Depth)`, Pitch Bend → `Pitch Bend`.

## Parameters (55)

- Yard 1: Start Shape, End Shape, Morph, Start Phase, Blank
- Yard 2: Start Shape, End Shape, Morph, Start Phase, Blank
- Oscillator: Yard 1/2 Balance, Coarse, Fine, Unison, Spread
- Amp Envelope: Attack, Decay, Sustain, Release
- Filter: Type, Cutoff, Resonance, Env Amt, Key Track, Key Tracking Invert, Attack, Decay, Sustain, Release
- LFO 1 / LFO 2: Rate, Shape, Tempo Sync, To Pitch, To Filter, To Amp, To Morph 1, To Morph 2, To Balance
- Output: Velocity → Amp, Velocity → Cutoff, Master Volume, Mod Wheel, Pitch Bend, Output Drive, Output Shape, Output Hard Limit

## State format

- `'YRGN'` **v2** stores all 55 normalized parameters followed by both 512-sample custom cycles (Yard 1, then Yard 2).
- **v1** states using the same `'YRGN'` tag (54 parameters, no custom cycles) still load: the two custom cycles default to sine and `Output Hard Limit` defaults to Off. Unknown trailing data is ignored. States from sibling plug-ins (`'YDGN'` Yard Gnomes, Granny's Yard Gnome, DualMorph) are not accepted.
- The controller and processor both own a copy of the custom cycles; pencil edits travel from controller to processor as a `CustomWave` message carrying the generator index and the 512-float cycle. Both sides serialize the same v2 state, so the drawn waves persist with a project or preset.

## Build (Windows)

Prerequisites: CMake 3.25+, Visual Studio 2022 C++ toolchain, Git.

```powershell
& 'C:\Program Files\Git\bin\git.exe' clone --depth 1 --recurse-submodules --shallow-submodules https://github.com/steinbergmedia/vst3sdk.git external/vst3sdk
& 'C:\Program Files\CMake\bin\cmake.exe' -S . -B build -G "Visual Studio 17 2022" -A x64 -DSMTG_CREATE_PLUGIN_LINK=0
& 'C:\Program Files\CMake\bin\cmake.exe' --build build --config Release --parallel 8
```

Outputs:
- `build\VST3\Release\YarrrGnome.vst3` — VST3 bundle
- `build\Release\yarrr_gnome_tests.exe` — offline DSP verification suite
- `build\bin\Release\validator.exe` — Steinberg VST3 plug-in validator

Run verification:

```powershell
& '.\build\Release\yarrr_gnome_tests.exe'
& '.\build\bin\Release\validator.exe' '.\build\VST3\Release\YarrrGnome.vst3'
```

## Install

Copy `build\VST3\Release\YarrrGnome.vst3` into your VST3 folder. On Windows the per-user folder is:

```
%LOCALAPPDATA%\Programs\Common\VST3\YarrrGnome.vst3
```

It can be installed alongside DualMorph, Granny's Yard Gnome, and Yard Gnomes (separate bundle name, FUIDs, and state tag). Rescan plug-ins in your DAW if it was already running.
