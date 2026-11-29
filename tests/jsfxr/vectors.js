// XSound conformance vectors from jsfxr itself (D-43): sfxr.js here is chr15m/jsfxr's, vendored unchanged
// (public domain, UNLICENSE; master b7b6aa2 of 2026-05-05, sha256 6095a6358e654bc3...). For each
// Continuum PLAY definition below this script parses it (as readSoundParams), builds a jsfxr SoundEffect
// from the unitless sliders, overrides the fields that come from Continuum's physical units (the mapping
// in src/audio_xsound.cpp's header), swaps Math.random for .NET's Random (src/netrandom.h) seeded per
// case and renders with jsfxr's own getRawBuffer.
//   node tests/jsfxr/vectors.js <out.bin>      then: conformance --xsound <out.bin> tests/jsfxr/golden.txt
// Lines (format of tests/conformance.cpp xsoundTest): "S name hex seed n" + n int16 LE (jsfxr's samples),
// "X name hex seed parse message" (refused), "G name hex seed" (Continuum extras: golden, C++ self-check).
"use strict";
const fs = require("fs"), path = require("path");

// sfxr.js as a CommonJS module; it requires riffwave.js, which getRawBuffer does not use.
const jsfxr = (() => {
  const src = fs.readFileSync(path.join(__dirname, "sfxr.js"), "utf8");
  const module = { exports: {} };
  new Function("module", "exports", "require", src)(module, module.exports, () => function RIFFWAVE() {});
  return module.exports;
})();

// .NET's seeded System.Random (src/netrandom.h)
class NetRandom {
  constructor(seed) {
    const MAX = 2147483647, a = new Array(56).fill(0);
    let mj = 161803398 - (seed === -2147483648 ? MAX : Math.abs(seed)), mk = 1;
    a[55] = mj;
    for (let i = 1, ii = 0; i < 55; i++) {
      if ((ii += 21) >= 55) ii -= 55;
      a[ii] = mk;
      mk = mj - mk;
      if (mk < 0) mk += MAX;
      mj = a[ii];
    }
    for (let k = 1; k < 5; k++)
      for (let i = 1; i < 56; i++) {
        const n = i + 30 >= 55 ? i + 30 - 55 : i + 30;
        a[i] -= a[1 + n];
        if (a[i] < 0) a[i] += MAX;
      }
    Object.assign(this, { a, inext: 0, inextp: 21 });
  }
  nextDouble() {
    const MAX = 2147483647, a = this.a;
    if (++this.inext >= 56) this.inext = 1;
    if (++this.inextp >= 56) this.inextp = 1;
    let v = a[this.inext] - a[this.inextp];
    if (v === MAX) v--;
    if (v < 0) v += MAX;
    a[this.inext] = v;
    return v * (1.0 / MAX);
  }
}

// PLAY definitions: flags, then values in reader order; plain numbers are float32 (big-endian), B(n) a byte.
const WT = 1 << 15, ENV = 1 << 14, PUNCH = 1 << 13, FREQ = 1 << 12, VIB = 1 << 11, ARP = 1 << 10, DUTY = 1 << 9,
  REP = 1 << 8, FLA = 1 << 7, PHA = 1 << 6, LPF = 1 << 5, HPF = 1 << 4, BITS = 1 << 3, RATE = 1 << 2;
const B = (n) => ({ b: n });
function D(flags, ...v) {
  const out = [flags >> 8 & 255, flags & 255];
  for (const x of v) {
    if (typeof x === "object") out.push(x.b & 255);
    else { const d = new DataView(new ArrayBuffer(4)); d.setFloat32(0, x); for (let i = 0; i < 4; i++) out.push(d.getUint8(i)); }
  }
  return Buffer.from(out);
}

// readSoundParams (src/audio_xsound.cpp)
function parse(buf) {
  let a = 0;
  const f = () => { const v = buf.readFloatBE(a); a += 4; return v; }, b = () => buf[a++] ?? 0;
  const valid = (t) => t <= 21 || (t >= 50 && t <= 52) || t === 100;
  const flags = buf.readUInt16BE(0); a = 2;
  const on = (bit) => (flags >> bit & 1) !== 0;
  const p = { waveType: 0, complex: [], envelopeAttack: 0, envelopeSustain: 0, envelopePunch: 0, envelopeDecay: 0,
    freqLimit: 0, freqRamp: 0, freqDramp: 0, sampleRate: 44100, bitDepth: 16, frequency: 440, soundVolume: 0.5,
    dutyCycle: 0, dutyCycleRamp: 0, lpfFreq: 1, lpfRamp: 0, lpfResonance: 0, hpfFreq: 0, hpfRamp: 0,
    vibratoDepth: 0, vibratoSpeed: 0, arpeggioMod: 0, arpeggioSpeed: 0, repeatSpeed: 0,
    flangerOffset: 0, flangerRamp: 0, phaserOffset: 0, phaserSweep: 0 };
  p.frequency = f(); p.envelopeSustain = f(); p.soundVolume = f();
  if (on(15)) {
    p.waveType = b();
    if (!valid(p.waveType)) throw "Invalid wave type value: " + p.waveType;
    if (p.waveType === 100)
      for (let n = b(); n > 0; n--) {
        const t = b(), w = b();
        if (!valid(t)) throw "Invalid wave type value: " + t;
        if (p.complex.some((e) => e[0] === t)) throw "An item with the same key has already been added. Key: " + t;
        p.complex.push([t, w]);
      }
  }
  if (on(14)) { p.envelopeAttack = f(); p.envelopeDecay = f(); }
  if (on(13)) p.envelopePunch = f();
  if (on(12)) { p.freqLimit = f(); p.freqRamp = f(); p.freqDramp = f(); }
  if (on(11)) { p.vibratoDepth = f(); p.vibratoSpeed = f(); }
  if (on(10)) { p.arpeggioMod = f(); p.arpeggioSpeed = f(); }
  if (on(9)) { p.dutyCycle = f(); p.dutyCycleRamp = f(); }
  if (on(8)) p.repeatSpeed = f();
  if (on(7)) { p.flangerOffset = f(); p.flangerRamp = f(); }
  if (on(6)) { p.phaserOffset = f(); p.phaserSweep = f(); }
  if (on(5)) { p.lpfFreq = f(); p.lpfRamp = f(); p.lpfResonance = f(); }
  if (on(4)) { p.hpfFreq = f(); p.hpfRamp = f(); }
  if (on(3)) p.bitDepth = b();
  if (on(2)) p.sampleRate = f();
  return p;
}

const JSFXR_WAVE = { 3: jsfxr.waveforms.SQUARE, 7: jsfxr.waveforms.SAWTOOTH, 0: jsfxr.waveforms.SINE, 50: jsfxr.waveforms.NOISE };
const isJsfxr = (p) => p.waveType in JSFXR_WAVE && p.phaserOffset === 0 && p.phaserSweep === 0 &&
  (p.bitDepth === 8 || p.bitDepth === 16) && p.envelopeAttack + p.envelopeSustain + p.envelopeDecay < 60;   // jsfxr has no 60 s cap

// jsfxr renders the definition: sliders as they are, physical fields mapped (period from Hz, envelope
// from seconds); the frequency slide is additive in Hz, so period and periodMult become accessors.
function render(p, seed) {
  const ps = new jsfxr.Params();
  Object.assign(ps, {
    wave_type: JSFXR_WAVE[p.waveType], p_env_punch: p.envelopePunch,
    p_vib_strength: p.vibratoDepth, p_vib_speed: p.vibratoSpeed, p_arp_mod: p.arpeggioMod, p_arp_speed: p.arpeggioSpeed,
    p_duty: p.dutyCycle, p_duty_ramp: p.dutyCycleRamp, p_repeat_speed: p.repeatSpeed,
    p_pha_offset: p.flangerOffset, p_pha_ramp: p.flangerRamp,
    p_lpf_freq: p.lpfFreq, p_lpf_ramp: p.lpfRamp, p_lpf_resonance: p.lpfResonance, p_hpf_freq: p.hpfFreq, p_hpf_ramp: p.hpfRamp,
    sound_vol: p.soundVolume, sample_rate: 44100, sample_size: p.bitDepth,   // 44100: jsfxr averages nothing
  });
  const rate = p.sampleRate, k = rate * 8;
  const se = Object.create(jsfxr.SoundEffect.prototype);
  const original = jsfxr.SoundEffect.prototype.initForRepeat;
  se.initForRepeat = function () {
    this._raw = true;   // jsfxr's own period fields are replaced below
    original.call(this);
    this._raw = false;
    this._freq = p.frequency; this._ramp = p.freqRamp; this._dramp = p.freqDramp;
    this._period = this._freq > 0 ? k / this._freq : Infinity;
    this.periodMax = p.freqLimit > 0 ? k / p.freqLimit : 100000.0 * rate / 44100;
    this.enableFrequencyCutoff = p.freqLimit > 0;
  };
  Object.defineProperty(se, "periodMult", {   // "periodMult += periodMultSlide": one additive slide step
    get() { return 1; },
    set(v) { if (this._raw) return; this._ramp += this._dramp; this._freq += this._ramp; this._slid = true; },
  });
  Object.defineProperty(se, "period", {
    get() { return this._period; },
    set(v) {
      if (this._raw) return;
      if (this._slid) { this._slid = false; this._period = this._freq > 0 ? k / this._freq : Infinity; }
      else { this._period = v; this._freq = k / v; }   // arpeggio jump, periodMax clamp
    },
  });
  se.init(ps);
  se.envelopeLength = [Math.floor(p.envelopeAttack * rate), Math.floor(p.envelopeSustain * rate), Math.floor(p.envelopeDecay * rate)];
  const rnd = new NetRandom(seed), saved = Math.random;
  Math.random = () => rnd.nextDouble();
  let buf;
  try { buf = se.getRawBuffer().buffer; } finally { Math.random = saved; }
  const out = [];
  if (p.bitDepth === 8) for (const v of buf) out.push((v - 128) * 256);
  else for (let i = 0; i < buf.length; i += 2) out.push(((buf[i + 1] << 8 | buf[i]) << 16) >> 16);
  return out;
}

function* cases() {
  // jsfxr's waves, plain and with every jsfxr effect
  for (const w of [0, 3, 7, 50]) {
    yield [`w${w}`, D(WT | ENV | DUTY, 440, 0.1, 0.5, B(w), 0.01, 0.1, 0.3, 0.2)];
    yield [`w${w}-mod`, D(WT | ENV | FREQ | VIB | ARP | DUTY | RATE, 1234.5, 0.15, 0.4, B(w),
      0.02, 0.05, 100, -0.02, 0.000001, 0.4, 0.5, 0.3, 0.7, 0.25, -0.6, 22050)];
    yield [`w${w}-fx`, D(WT | PUNCH | REP | FLA | LPF | HPF, 220, 0.2, 0.3, B(w),
      0.5, 0.6, 0.3, 0.05, 0.4, 0.1, 0.7, 0.2, 0.1, -0.5)];
    yield [`w${w}-8bit`, D(WT | ENV | LPF | BITS, 330, 0.1, 0.6, B(w), 0.02, 0.1, 0.5, 0.2, 0.3, B(8))];
  }
  // envelopes (0-length stages give jsfxr's NaN sample: 0)
  yield ["env-attack", D(ENV, 440, 0, 0.5, 0.2, 0)];
  yield ["env-decay", D(ENV, 440, 0, 0.5, 0, 0.2)];
  yield ["env-zero-sustain", D(WT | ENV, 440, 0, 0.5, B(3), 0, 0.1)];
  yield ["env-all-zero", D(WT, 440, 0, 0.5, B(3))];
  yield ["env-punch", D(ENV | PUNCH, 300, 0.1, 0.5, 0.05, 0.1, 1.5)];
  yield ["env-negpunch", D(WT | ENV | PUNCH, 300, 0.1, 0.5, B(7), 0.05, 0.1, -0.7)];
  // frequency: additive slides, cutoff ends the sound, limit 0 clamps at jsfxr's periodMax
  yield ["slide-up", D(WT | FREQ, 200, 0.3, 0.4, B(3), 0, 0.02, 0)];
  yield ["slide-down-cutoff", D(WT | FREQ, 1000, 0.5, 0.4, B(7), 300, -0.05, -0.000001)];
  yield ["slide-down-clamp", D(WT | FREQ, 1000, 0.5, 0.4, B(0), 0, -0.05, 0)];
  yield ["slide-dramp", D(WT | FREQ, 300, 0.4, 0.4, B(3), 20, 0, 0.0000005)];
  yield ["freq-zero", D(WT, 0, 0.05, 0.5, B(3))];
  yield ["freq-neg", D(WT | FREQ, -440, 0.05, 0.5, B(7), 10, 0, 0)];
  yield ["freq-high", D(WT, 30000, 0.05, 0.5, B(3))];
  // vibrato, arpeggio (single jump; speed 1 = off), duty sweeps
  yield ["vibrato", D(WT | VIB, 440, 0.3, 0.5, B(0), 0.3, 0.4)];
  yield ["vibrato-deep", D(WT | VIB, 440, 0.3, 0.5, B(3), 1, 1)];
  yield ["arp-up", D(WT | ARP, 600, 0.3, 0.5, B(3), 0.5, 0.8)];
  yield ["arp-down", D(WT | ARP, 600, 0.3, 0.5, B(7), -0.5, 0.5)];
  yield ["arp-off", D(WT | ARP, 600, 0.1, 0.5, B(3), 0.5, 1)];
  yield ["duty-sweep", D(WT | DUTY, 440, 0.4, 0.5, B(3), 0.1, 0.3)];
  yield ["duty-sweep-neg", D(WT | DUTY, 440, 0.4, 0.5, B(7), 0.9, -0.4)];
  // repeat (resets frequency, slides, duty, arpeggio; not envelope, filters, flanger)
  yield ["repeat", D(WT | REP | DUTY | FREQ, 400, 0.3, 0.5, B(3), 0.5, 0.2, 0.5, 0, 0.01, 0)];
  yield ["repeat-arp", D(WT | REP | ARP, 400, 0.3, 0.5, B(7), 0.3, 0.4, 0.9)];
  // filters
  yield ["lpf", D(WT | LPF, 880, 0.2, 0.5, B(7), 0.3, 0.1, 0.8)];
  yield ["lpf-down", D(WT | LPF, 880, 0.2, 0.5, B(3), 0.9, -0.5, 0.2)];
  yield ["lpf-res", D(WT | LPF, 220, 0.2, 0.5, B(50), 0.2, 0, 1)];
  yield ["hpf", D(WT | HPF, 880, 0.2, 0.5, B(7), 0.2, 0.5)];
  yield ["hpf-down", D(WT | HPF, 880, 0.2, 0.5, B(7), 0.6, -0.3)];
  yield ["hpf-up-cap", D(WT | HPF, 880, 0.2, 0.5, B(3), 0.9, 1)];
  // flanger (bit 7: jsfxr's "phaser")
  yield ["flanger", D(WT | FLA, 500, 0.2, 0.5, B(7), 0.3, 0.1)];
  yield ["flanger-neg", D(WT | FLA, 500, 0.2, 0.5, B(3), -0.2, -0.05)];
  yield ["flanger-sweep", D(WT | FLA, 500, 0.2, 0.5, B(0), 0, 0.3)];
  // volume, clipping, sample rates
  yield ["vol-clip", D(WT, 440, 0.1, 1.5, B(0))];
  yield ["vol-zero", D(WT, 440, 0.05, 0, B(7))];
  yield ["vol-neg", D(WT, 440, 0.1, -0.5, B(7))];
  for (const r of [8000, 11025, 22050, 48000]) yield [`rate${r}`, D(WT | RATE, 440, 0.05, 0.5, B(7), r)];
  // guest definitions: PRISMFALL's plat_audio_flush layout, the tests' programs, the boot sound without its phaser
  yield ["prismfall-ok", D(WT | ENV | PUNCH | FREQ | VIB | ARP | DUTY | LPF, 880, 0.03, 0.26, B(3), 0, 0.08, 0.3,
    20, 0, 0, 0, 0, -0.16, 0.7, 0.2, 0, 1, 0, 0)];
  yield ["prismfall-drop", D(WT | ENV | PUNCH | FREQ | VIB | ARP | DUTY | LPF, 90, 0.02, 0.34, B(50), 0, 0.14, 0.6,
    20, -3000 / 44100, 0, 0, 0, 0, 0, 0, 0, 1, 0, 0)];
  yield ["prismfall-laser", D(WT | ENV | PUNCH | FREQ | VIB | ARP | DUTY | LPF, 2000, 0.06, 0.3, B(7), 0, 0.3, 0.2,
    20, -150000 / 44100, 0, 0, 0, 0, 0, 0, 0, 0.7, 0, 0)];
  yield ["exec-nnn", D(0, 440, 2, 1)];
  yield ["play-env", D(ENV, 440, 2, 0.3, 0.5, 0.8)];
  // refused definitions (the machine halts, D-16)
  yield ["bad-wave", D(WT, 440, 0.1, 1, B(22))];
  yield ["bad-complex", D(WT, 440, 0.1, 1, B(100), B(2), B(0), B(10), B(60), B(10))];
  yield ["dup-complex", D(WT, 440, 0.1, 1, B(100), B(2), B(3), B(10), B(3), B(20))];
  // Continuum extras (golden): every other wave, plain and modulated, COMPLEX, phaser, other bit depths
  for (const w of [1, 2, 4, 5, 6, 8, 9, 10, 11, 12, 13, 14, 15, 16, 17, 18, 19, 20, 21, 51, 52]) {
    yield [`x${w}`, D(WT | ENV | DUTY, 440, 0.1, 0.5, B(w), 0.01, 0.1, 0.3, 0.2)];
    yield [`x${w}-mod`, D(WT | ENV | FREQ | VIB | ARP | DUTY | LPF | FLA | RATE, 1234.5, 0.15, 0.4, B(w),
      0.02, 0.05, 100, -0.02, 0.000001, 0.4, 0.5, 0.3, 0.7, 0.25, -0.6, 0.5, 0.1, 0.3, 0.2, 0.1, 22050)];
  }
  yield ["complex", D(WT, 440, 0.2, 0.5, B(100), B(3), B(0), B(10), B(3), B(20), B(7), B(100))];
  yield ["complex-noise", D(WT | DUTY, 330, 0.2, 0.5, B(100), B(4), B(50), B(150), B(0), B(40), B(52), B(30), B(17), B(25), 0.4, 0.1)];
  yield ["complex-nested", D(WT, 440, 0.1, 0.5, B(100), B(2), B(100), B(50), B(7), B(99))];
  yield ["complex-empty", D(WT, 440, 0.1, 0.5, B(100), B(0))];
  yield ["phaser", D(WT | PHA, 500, 0.2, 0.5, B(7), 0.5, 0.9)];
  yield ["phaser-neg", D(WT | PHA, 500, 0.2, 0.5, B(3), -0.3, 0.2)];
  yield ["phaser-huge", D(WT | PHA, 440, 0.05, 0.5, B(0), 0.1, 1e5)];
  yield ["boot-sound", D(WT | ENV | REP | PHA, 700, 0.05, 0.1, B(3), 0, 0.05, 0.5, 0.5, 0.9)];
  for (const bd of [0, 1, 4, 12, 24]) yield [`bits${bd}`, D(WT | BITS, 440, 0.05, 0.5, B(0), B(bd))];
  yield ["endless", D(WT, 440, 1e9, 0.3, B(3))];   // cut at 60 s
}

const outPath = process.argv[2];
if (!outPath) { console.error("usage: node vectors.js <out.bin>"); process.exit(2); }
const parts = [];
let seed = 1000, nS = 0, nX = 0, nG = 0, samples = 0;
for (const [name, def] of cases()) {
  seed++;
  const head = `${name} ${def.toString("hex").toUpperCase()} ${seed}`;
  let p;
  try { p = parse(def); } catch (e) { parts.push(Buffer.from(`X ${head} parse ${e}\n`)); nX++; continue; }
  if (!isJsfxr(p)) { parts.push(Buffer.from(`G ${head}\n`)); nG++; continue; }
  const pcm = render(p, seed), b = Buffer.alloc(pcm.length * 2);
  pcm.forEach((v, i) => b.writeInt16LE(v, i * 2));
  parts.push(Buffer.from(`S ${head} ${pcm.length}\n`), b);
  nS++;
  samples += pcm.length;
}
fs.writeFileSync(outPath, Buffer.concat(parts));
console.log(`jsfxr vectors: ${nS} rendered by sfxr.js (${samples} samples), ${nX} refused, ${nG} golden -> ${outPath}`);
