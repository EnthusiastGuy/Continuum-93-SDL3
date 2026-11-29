# Sound: PLAY and the XSound synth

For guest programmers and tracker authors. `PLAY nnn` / `PLAY rrr` (24-bit address, immediate or in a
register) reads a **sound definition** at that address and plays it. Registers, flags and RAM are not
changed; the CPU does not wait. The synth is jsfxr's (sfxr.me) with physical units and some extra waves
(DECISIONS D-43). If you know sfxr.me, the sliders are the same; frequency, envelope and slides are in
Hz and seconds instead.

## The definition

Big-endian, as all guest memory. Floats are IEEE 754 single precision (4 bytes; `#DB 440.0` in the
assembler). The definition is read when PLAY runs, so the guest may reuse the buffer right after.

| Bytes | Field | Notes |
|-------|-------|-------|
| 2 | flags | which optional blocks follow (bits 15..2, below); bits 1 and 0 unused |
| 4 | frequency (Hz) | start pitch; a note: `440 x 2^((n - 69) / 12)` |
| 4 | sustain (s) | envelope sustain time |
| 4 | volume | 0..1 typical; see Loudness |

Then, in this order, each block only when its flag bit is set:

| Bit | Block | Fields (type) | Default when absent |
|-----|-------|---------------|---------------------|
| 15 | wave | type (byte); if type is 100 (COMPLEX): count (byte), then count x (type byte, weight byte) | 0 SINE |
| 14 | envelope | attack (s), decay (s) | 0, 0 |
| 13 | punch | punch | 0 |
| 12 | frequency slide | limit (Hz), ramp (Hz per sample), delta ramp (Hz per sample per sample) | 0, 0, 0 |
| 11 | vibrato | depth, speed | 0, 0 |
| 10 | arpeggio | mod, speed | 0, 0 |
| 9 | duty | duty, duty ramp | 0, 0 |
| 8 | repeat | speed | 0 (off) |
| 7 | flanger | offset, sweep | 0, 0 |
| 6 | phaser | offset, sweep | 0, 0 (off) |
| 5 | low-pass | cutoff, ramp, resonance | 1 (off), 0, 0 |
| 4 | high-pass | cutoff, ramp | 0, 0 |
| 3 | bit depth | bits (byte) | 16 |
| 2 | sample rate | Hz (float) | 44100 |

An invalid wave type, or a COMPLEX list naming a type twice, halts the machine (as the reference did).

## What each field does

"Per sample" means per output sample at the sound's sample rate. jsfxr's slider timings assume 44.1 kHz;
at another rate they scale with it (at 22050 Hz a repeat speed gives twice the time).

- **frequency** (Hz). The oscillator period is `rate x 8 / frequency` sub-samples (8x oversampling), at
  least 8: frequencies above the sample rate are not reproduced. 0 or negative: the lowest pitch, or the
  sound ends at once if a frequency limit is set (below).
- **envelope**: attack, sustain, decay in seconds, each `floor(seconds x rate)` samples. Volume rises
  0 to 1 in the attack, holds in the sustain, falls 1 to 0 in the decay; the sound ends after the decay.
  A 0-length stage is skipped (it costs one silent sample).
- **punch**: the sustain starts at `1 + 2 x punch` and falls to 1 (0..1; negative dips instead).
- **frequency slide**: each sample `ramp += delta ramp; frequency += ramp`. A ramp of `h / rate` slides
  h Hz per second. **limit > 0**: when the frequency falls below it the sound **ends** (a falling
  laser that cuts off). Limit 0: the frequency stops at about 3.5 Hz and the sound goes on.
- **vibrato**: depth 0..1 moves the period by up to +-depth/2; speed 0..1 is `speed^2 x 0.01` radians per
  sample (0.3: 6 Hz, 0.5: 18 Hz, 1: 70 Hz at 44.1 kHz). Off when depth is 0.
- **arpeggio**: one pitch jump, `floor((1 - speed)^2 x 20000 + 32)` samples after the start (speed 1: never).
  mod > 0 jumps up by `1 / (1 - 0.9 x mod^2)` (mod 0.745 is an octave), mod < 0 jumps down by
  `1 + 10 x mod^2`. The jump time counts from the sound's start, also after a repeat.
- **duty** 0..1: SQUARE is high for `0.5 - duty / 2` of each period (0: 50%, 0.5: 25%, 1: silent);
  SAWTOOTH's peak moves from the middle (0: a triangle) to the start (1: a falling saw). duty ramp slides
  it by `ramp x 0.00005` of a period per sample (negative widens). Several extra waves read the duty as
  a 0..1 knob (list below).
- **repeat** speed 0..1: every `floor((1 - speed)^2 x 20000 + 32)` samples the frequency, slides, duty,
  arpeggio and phaser restart (the envelope, filters and flanger do not). 0: off.
- **flanger** (sfxr's "phaser"): offset -1..1 is a delay of `offset^2 x 1020` sub-samples added to the
  sound; sweep -1..1 changes the delay by `sweep^2` sub-samples per sample (sign kept).
- **phaser** (Continuum's own): like the flanger, delay `offset^2 x 1024` sub-samples, sweep `sweep^2`
  per sub-sample, restarted by repeat. Off when both are 0.
- **low-pass**: cutoff 0..1 (1: off). With `w = 0.1 x cutoff^3` the corner is about
  `352800 x w / (1 - w)` Hz at 44.1 kHz (0.2: 280 Hz, 0.5: 4.5 kHz, 0.8: 19 kHz); ramp -1..1 multiplies the cutoff by `1 + ramp x 0.0001` per sub-sample;
  resonance 0..1 sharpens it.
- **high-pass**: cutoff 0..1 (0: off, apart from sfxr's slight DC block); ramp -1..1 multiplies it by `1 + ramp x 0.0003` per sample.
- **bit depth** 1..16: the output is quantised to that many bits (8 = sfxr's 8-bit). Other values: 16.
- **sample rate**: 8000..48000 Hz; the sound is synthesised at that rate. Outside it the sound is
  dropped (logged once).

## Loudness

The gain is `e^volume - 1` (0.5 gives 0.65) and nothing is normalised, as in jsfxr. jsfxr also doubles
every sound (its flanger at offset 0 adds the signal to itself), so the peak is about
`2 x wave peak x (e^volume - 1)`. Waves with a +-1 peak (SINE, SAWTOOTH, NOISE, most extras) reach full
scale at volume 0.41 and clip above it; SQUARE and PULSEWAVE (+-0.5) at volume 0.69. A flanger or phaser
can add up to another x2. Output is clamped, never wrapped. Several sounds at once add up and the mix is
clipped at full scale, so leave headroom (for 4 channels, volume about 0.15 on +-1 waves).

## Wave types

jsfxr's four (exact): **0 SINE**, **3 SQUARE** (+-0.5, duty), **7 SAWTOOTH** (duty-skewed),
**50 NOISE** (pitched: 32 random values replaced every period, so the frequency colours it).

Continuum's extras (all follow the note's pitch and the slides, vibrato and arpeggio):

| Type | Name | Sound |
|------|------|-------|
| 1 | CLIPPEDSINE | sine clipped at +-(1 - duty) |
| 2 | HALFSINE | positive half of a sine |
| 4 | PULSEWAVE | +-0.5, high for `duty` of the period (duty 0: silent, 0.5: square) |
| 5 | TRIANGLE | triangle +-1 |
| 6 | RAMPWAVE | rises for `duty` of the period, then falls (0: falling saw, 1: rising saw) |
| 8 | REVERSESAWTOOTH | falling saw |
| 9 | BREAKER | a two-period shape, buzzy |
| 10 | TAN | tangent, clipped at +-1 |
| 11 | EXPONENTIAL | `2^sine - 1` |
| 12 | WAVEFOLDING | sine folded back at +-duty |
| 13 | WHISTLE | sine with a 5 Hz, +-5% pitch wobble |
| 14 | ORGAN | sine + octave/2 + two octaves/4 |
| 15 | FORMANT | sine/2 + fixed 730, 1090, 2440 Hz partials (vowel-like) |
| 16 | RINGMODULATION | sine x a sine at `duty x` the note |
| 17 | LFO | white noise with a `duty x 20` Hz tremolo |
| 18 | WARPEDSINE | sine, phase-modulated at a quarter of the note |
| 19 | FRACTALSAWTOOTH | saw x (1 + 0.5 x a sine at a tenth of the note) |
| 20 | DETUNEDSINE | two sines, the second at 0.995 x (chorus) |
| 21 | PHASEDISTORDETSINE | Casio-style phase distortion: duty 0 a sine, toward 1 brighter |
| 51 | PINKNOISE | pink-ish noise (not pitched) |
| 52 | GAUSSIANNOISE | gaussian noise, sigma 0.5 (not pitched) |
| 100 | COMPLEX | sum of the listed types, each x weight / 100 (weight byte 0..255); a COMPLEX member adds 0 |

The "duty" these read is the duty field (0..1) plus its ramp.

## How many, and when

- Up to **64 sounds** play at once. A PLAY while 64 play is dropped (logged once until one ends).
- A sound plays for its envelope (attack + sustain + decay), less if a frequency limit cuts it, at
  most **60 s**.
- PLAY costs the CPU about 20 ns plus a short queue lock; it never waits for synthesis. The sound is
  synthesised while it plays.
- **Latency**: the APU starts a sound as soon as it is PLAYed: the APU thread wakes on it, then up to
  one audio device buffer passes (10-21 ms with SDL's defaults, logged at start as "N-frame buffer").
- **Sounds PLAYed together start together**: PLAYs that come within 0.3 ms of each other (any number in
  one guest frame, up to 2 ms) start in the same device buffer, sample-aligned. Sounds from different
  frames start with the frames' timing, give or take one device buffer: not sample-accurate.
- Up to 64 PLAYs can wait for the APU at a time; more in one burst are dropped (logged).
- Without an audio device (or in the test runner) PLAY does nothing.

## Changes from the earlier synth (D-43)

Definitions keep their format and units, but sound different: SQUARE has a duty and is half as loud
before jsfxr's x2; SAWTOOTH defaults to a triangle (duty 1 for a saw, or use 6 RAMPWAVE / 8
REVERSESAWTOOTH); NOISE is pitched; there is no normalisation (volume is now an absolute gain, see
Loudness); the arpeggio is one jump (mod > 0 goes up) instead of a repeating climb; a frequency limit
ends the sound instead of holding the pitch; vibrato and duty behave as in sfxr. Each PLAY plays its own
definition (before, PLAYs made close together all played the last one).
