// XSound: the PLAY sound definition (XSoundParamsProcessing.cs + XSoundFlags.cs) and its synthesis,
// which is jsfxr's (github.com/chr15m/jsfxr sfxr.js: SoundEffect.init / initForRepeat / getRawBuffer)
// with Continuum's physical units and its extra waves, COMPLEX mixing and phaser (D-43, docs/SOUND.md).
// Not the reference's generator any more: that one had drifted from sfxr (D-21 superseded by D-43).
// jsfxr parts follow sfxr.js expression for expression, in doubles, so tests/jsfxr (sfxr.js itself)
// gives the same int16 samples. Mapping of the physical fields (k = sub-samples per second = rate * 8):
//   period = k / frequency, slid additively in Hz per sample (ramp += dramp; frequency += ramp);
//   periodMax = k / freqLimit (the sound ends past it), or jsfxr's 100000 at 44.1 kHz when freqLimit is 0;
//   envelope stage lengths = floor(seconds * rate); synthesis runs at the sound's own rate (jsfxr: 44.1 kHz).
#include <array>
#include <cmath>
#include <utility>

#include "audio.h"
#include "machine.h"
#include "netrandom.h"

namespace c93 {

namespace {
constexpr double kPi = 3.141592653589793;   // Math.PI
constexpr int OVERSAMPLING = 8;
bool validWave(uint8_t t) { return t <= 21 || (t >= 50 && t <= 52) || t == 100; }
} // namespace

struct XSound {
    using Fn = int (*)(XSound&, int16_t*, int);
    XSoundParams p;
    NetRandom rnd;
    Fn fn;
    double rate, k;                         // samples and sub-samples per second
    // initForRepeat state
    double elapsedSinceRepeat = 0, freq, ramp, dramp, period, periodMax;
    bool cutoff;
    double dutyCycle, dutyCycleSlide, arpMult, arpTime;
    // init state
    double fltw, fltw_d, fltdmp, flthp, flthp_d, vibSpeed, vibAmp, envLen[3], punch;
    double flangerOffset, flangerSlide, repeatTime, gain;
    int bits;
    // getRawBuffer locals
    double fltp = 0, fltdp = 0, fltphp = 0, vibPhase = 0, noise[32];
    int stage = 0;
    double envElapsed = 0;
    int64_t phase = 0, iperiod = OVERSAMPLING, t = 0, cap, cycles = 0, sub = 0;
    int ipp = 0;
    bool done = false;
    double flanger[1024]{};
    // Continuum extras: phaser, and the extra waves' state
    bool phaserOn;
    double phOffset = 0, phSlide = 0, phaser[1024]{};
    int phPos = 0;
    double fp = 0, dRaw = 0, fNow = 0;   // oscillator inputs: phase in the period, duty slider, note Hz
    double ringPhase = 0, detunePhase = 0, pink[3]{};
    bool complexNoise = false;

    void initForRepeat() {
        elapsedSinceRepeat = 0;
        freq = p.frequency;
        ramp = p.freqRamp;
        dramp = p.freqDramp;
        period = freq > 0 ? k / freq : INFINITY;
        periodMax = p.freqLimit > 0 ? k / p.freqLimit : 100000.0 * rate / 44100;
        cutoff = p.freqLimit > 0;
        dutyCycle = 0.5 - p.dutyCycle * 0.5;
        dutyCycleSlide = -p.dutyCycleRamp * 0.00005;
        double am = p.arpeggioMod;
        arpMult = am >= 0 ? 1 - std::pow(am, 2) * .9 : 1 + std::pow(am, 2) * 10;
        arpTime = std::floor(std::pow(1 - double(p.arpeggioSpeed), 2) * 20000 + 32);
        if (p.arpeggioSpeed == 1) arpTime = 0;
        if (phaserOn) {   // Continuum: a repeat restarts the phaser too
            phOffset = std::pow(double(p.phaserOffset), 2) * 1024 * (p.phaserOffset < 0 ? -1 : 1);
            phSlide = std::pow(double(p.phaserSweep), 2) * (p.phaserSweep < 0 ? -1 : 1);
            phPos = 0;
            for (double& v : phaser) v = 0;
        }
    }

    XSound(const XSoundParams& q, int32_t seed) : p(q), rnd(seed) {
        rate = p.sampleRate;
        k = rate * OVERSAMPLING;
        phaserOn = p.phaserOffset != 0 || p.phaserSweep != 0;
        initForRepeat();
        fltw = std::pow(double(p.lpfFreq), 3) * 0.1;
        fltw_d = 1 + p.lpfRamp * 0.0001;
        fltdmp = 5 / (1 + std::pow(double(p.lpfResonance), 2) * 20) * (0.01 + fltw);
        if (fltdmp > 0.8) fltdmp = 0.8;
        flthp = std::pow(double(p.hpfFreq), 2) * 0.1;
        flthp_d = 1 + p.hpfRamp * 0.0003;
        vibSpeed = std::pow(double(p.vibratoSpeed), 2) * 0.01;
        vibAmp = p.vibratoDepth * 0.5;
        envLen[0] = std::floor(double(p.envelopeAttack) * rate);
        envLen[1] = std::floor(double(p.envelopeSustain) * rate);
        envLen[2] = std::floor(double(p.envelopeDecay) * rate);
        punch = p.envelopePunch;
        flangerOffset = std::pow(double(p.flangerOffset), 2) * 1020;
        if (p.flangerOffset < 0) flangerOffset = -flangerOffset;
        flangerSlide = std::pow(double(p.flangerRamp), 2) * 1;
        if (p.flangerRamp < 0) flangerSlide = -flangerSlide;
        repeatTime = std::floor(std::pow(1 - double(p.repeatSpeed), 2) * 20000 + 32);
        if (p.repeatSpeed == 0) repeatTime = 0;
        gain = std::exp(double(p.soundVolume)) - 1;
        bits = p.bitDepth >= 1 && p.bitDepth <= 16 ? p.bitDepth : 16;
        cap = int64_t(kXSoundMaxSeconds * rate);
        for (double& v : noise) v = rnd.nextDouble() * 2 - 1;   // jsfxr fills it for every wave
        for (int i = 0; i < p.complexCount; i++) complexNoise |= p.complexType[i] == 50;
        fn = pick();
    }
    Fn pick();

    double white() { return rnd.nextDouble() * 2 - 1; }
    double tNow() const { return double(sub) / k; }   // seconds: the extras with fixed-Hz parts
    double sine() const { return std::sin(fp * 2 * kPi); }

    // One sub-sample of wave W (fp = phase within the period, 0..1).
    template <int W> double osc() {
        if constexpr (W == 0) return sine();                                     // SINE (jsfxr)
        else if constexpr (W == 1) { double s = sine(), c = 1 - dRaw; return s < -c ? -c : s > c ? c : s; }   // CLIPPEDSINE
        else if constexpr (W == 2) { double s = sine(); return s > 0 ? s : 0; } // HALFSINE
        else if constexpr (W == 3) return fp < dutyCycle ? 0.5 : -0.5;           // SQUARE (jsfxr)
        else if constexpr (W == 4) return fp < dRaw ? 0.5 : -0.5;                // PULSEWAVE: duty is the high part
        else if constexpr (W == 5) return 1 - 4 * std::fabs(fp - 0.5);           // TRIANGLE
        else if constexpr (W == 6) return fp < dRaw ? -1 + 2 * fp / dRaw : 1 - 2 * (fp - dRaw) / (1 - dRaw);   // RAMPWAVE
        else if constexpr (W == 7) {                                              // SAWTOOTH (jsfxr)
            if (fp < dutyCycle) return -1 + 2 * fp / dutyCycle;
            return 1 - 2 * (fp - dutyCycle) / (1 - dutyCycle);
        }
        else if constexpr (W == 8) return 1 - 2 * fp;                            // REVERSESAWTOOTH
        else if constexpr (W == 9) return std::fabs(1 - (double(cycles & 1) + fp)) * (1 - fp);   // BREAKER (2-period shape)
        else if constexpr (W == 10) { double s = std::tan(fp * 2 * kPi); return s < -1 ? -1 : s > 1 ? 1 : s; }   // TAN
        else if constexpr (W == 11) return std::exp2(sine()) - 1;               // EXPONENTIAL
        else if constexpr (W == 12) { double s = sine(); return s > dRaw ? 2 * dRaw - s : s < -dRaw ? -2 * dRaw - s : s; }   // WAVEFOLDING
        else if constexpr (W == 13) return std::sin(fp * 2 * kPi - 0.01 * fNow * std::cos(2 * kPi * 5 * tNow()));   // WHISTLE: 5 Hz, +-5% pitch
        else if constexpr (W == 14) return sine() + 0.5 * std::sin(fp * 4 * kPi) + 0.25 * std::sin(fp * 8 * kPi);   // ORGAN
        else if constexpr (W == 15) {                                             // FORMANT: fixed formants at 730/1090/2440 Hz
            double s = tNow();
            return 0.5 * sine() + 0.3 * std::sin(2 * kPi * 730 * s) + 0.2 * std::sin(2 * kPi * 1090 * s) + 0.1 * std::sin(2 * kPi * 2440 * s);
        }
        else if constexpr (W == 16) {                                             // RINGMODULATION: by duty x the note
            double s = sine() * std::sin(ringPhase * 2 * kPi);
            ringPhase += dRaw / double(iperiod);
            ringPhase -= std::floor(ringPhase);
            return s;
        }
        else if constexpr (W == 17) return white() * 0.5 * (1 + std::sin(2 * kPi * dRaw * 20 * tNow()));   // LFO: noise, tremolo 0..20 Hz
        else if constexpr (W == 18) return std::sin(2 * kPi * (fp + 0.5 * std::sin(2 * kPi * (double(cycles & 3) + fp) / 4)));   // WARPEDSINE: PM by note/4
        else if constexpr (W == 19) {                                             // FRACTALSAWTOOTH: saw x (saw at note/10)
            double saw = 2 * (fp - std::floor(0.5 + fp));
            return saw + 0.5 * saw * std::sin(2 * kPi * (double(cycles % 10) + fp) / 10);
        }
        else if constexpr (W == 20) {                                             // DETUNEDSINE: + a second sine at 0.995 x
            double s = 0.5 * (sine() + std::sin(detunePhase * 2 * kPi));
            detunePhase += 0.995 / double(iperiod);
            detunePhase -= std::floor(detunePhase);
            return s;
        }
        else if constexpr (W == 21) {                                             // PHASEDISTORDETSINE: Casio-style knee
            double knee = 0.5 - 0.45 * dRaw;
            return std::sin(2 * kPi * (fp < knee ? 0.5 * fp / knee : 0.5 + 0.5 * (fp - knee) / (1 - knee)));
        }
        else if constexpr (W == 50) return noise[phase * 32 / iperiod];          // NOISE (jsfxr)
        else if constexpr (W == 51) {                                             // PINKNOISE (Paul Kellet's economy filter)
            // shortcut: coefficients are for 44.1 kHz but run at the 8x sub-sample rate, fine for effects; retune if pink must be exact
            double w = white();
            pink[0] = 0.99765 * pink[0] + w * 0.0990460;
            pink[1] = 0.96300 * pink[1] + w * 0.2965164;
            pink[2] = 0.57000 * pink[2] + w * 1.0526913;
            return (pink[0] + pink[1] + pink[2] + w * 0.1848) * 0.25;
        }
        else if constexpr (W == 52) {                                             // GAUSSIANNOISE (Box-Muller, sigma 0.5)
            double u1 = 1 - rnd.nextDouble(), u2 = rnd.nextDouble();
            return 0.5 * std::sqrt(-2 * std::log(u1)) * std::sin(2 * kPi * u2);
        }
        else if constexpr (W == 100) {                                            // COMPLEX: weighted sum, weight in % (0..255)
            double v = 0;
            for (int i = 0; i < p.complexCount; i++) v += any(p.complexType[i]) * (p.complexWeight[i] / 100.0);
            return v;
        }
        else return 0;
    }
    double any(uint8_t type) {   // COMPLEX's members (a nested COMPLEX gives 0)
        switch (type) {
#define C93_W(n) case n: return osc<n>();
        C93_W(0) C93_W(1) C93_W(2) C93_W(3) C93_W(4) C93_W(5) C93_W(6) C93_W(7) C93_W(8) C93_W(9) C93_W(10)
        C93_W(11) C93_W(12) C93_W(13) C93_W(14) C93_W(15) C93_W(16) C93_W(17) C93_W(18) C93_W(19) C93_W(20)
        C93_W(21) C93_W(50) C93_W(51) C93_W(52)
#undef C93_W
        default: return 0;
        }
    }

    // getRawBuffer's loop for n samples; one instance per wave x low-pass on/off x flanger on/off.
    template <int W, bool LPF, bool FLA> static int run(XSound& x, int16_t* out, int n) { return x.runT<W, LPF, FLA>(out, n); }
    template <int W, bool LPF, bool FLA> int runT(int16_t* out, int n) {
        constexpr bool needDuty = W == 1 || W == 4 || W == 6 || W == 12 || W == 16 || W == 17 || W == 21 || W == 100;
        int i = 0;
        for (; i < n; ++i, ++t) {
            if (t >= cap) { done = true; break; }
            if (repeatTime != 0 && ++elapsedSinceRepeat >= repeatTime) initForRepeat();
            if (arpTime != 0 && double(t) >= arpTime) {   // a single jump, at absolute t (also after repeats)
                arpTime = 0;
                period *= arpMult;
                freq = k / period;
            }
            ramp += dramp;
            freq += ramp;
            period = freq > 0 ? k / freq : INFINITY;
            if (period > periodMax) {
                period = periodMax;
                freq = k / periodMax;
                if (cutoff) { done = true; break; }
            }
            double rfperiod = period;
            if (vibAmp > 0) {
                vibPhase += vibSpeed;
                rfperiod = period * (1 + std::sin(vibPhase) * vibAmp);
            }
            double fip = std::floor(rfperiod);
            iperiod = fip >= OVERSAMPLING ? (fip < 0x1p40 ? int64_t(fip) : int64_t(1) << 40) : OVERSAMPLING;   // NaN -> 8
            dutyCycle += dutyCycleSlide;
            if (dutyCycle < 0) dutyCycle = 0;
            if (dutyCycle > 0.5) dutyCycle = 0.5;
            if constexpr (needDuty) dRaw = 1 - 2 * dutyCycle;   // back to the duty slider (0..1) for the extras
            if constexpr (W == 13 || W == 100) fNow = k / double(iperiod);
            if (++envElapsed > envLen[stage]) {
                envElapsed = 0;
                if (++stage > 2) { done = true; break; }
            }
            double envf = envElapsed / envLen[stage], env;
            if (stage == 0) env = envf;
            else if (stage == 1) env = 1 + (1 - envf) * 2 * punch;
            else env = 1 - envf;
            int iphase = 0;
            if constexpr (FLA) {
                flangerOffset += flangerSlide;
                double a = std::fabs(std::floor(flangerOffset));
                iphase = a <= 1023 ? int(a) : 1023;
            }
            if (flthp_d != 0) {
                flthp *= flthp_d;
                if (flthp < 0.00001) flthp = 0.00001;
                if (flthp > 0.1) flthp = 0.1;
            }
            double sample = 0;
            for (int si = 0; si < OVERSAMPLING; ++si, ++sub) {
                if (++phase >= iperiod) {
                    phase %= iperiod;
                    ++cycles;
                    if (W == 50 || (W == 100 && complexNoise))
                        for (double& v : noise) v = rnd.nextDouble() * 2 - 1;
                }
                fp = double(phase) / double(iperiod);
                double s = osc<W>();
                double pp = fltp;
                if constexpr (LPF) {
                    fltw *= fltw_d;
                    if (fltw < 0) fltw = 0;
                    if (fltw > 0.1) fltw = 0.1;
                    fltdp += (s - fltp) * fltw;
                    fltdp -= fltdp * fltdmp;
                    fltp += fltdp;
                } else fltp = s;
                fltphp += fltp - pp;
                fltphp -= fltphp * flthp;
                s = fltphp;
                if constexpr (FLA) {
                    flanger[ipp & 1023] = s;
                    s += flanger[(ipp - iphase + 1024) & 1023];
                    ipp = (ipp + 1) & 1023;
                } else s += s;   // jsfxr's flanger at offset 0 adds the sub-sample to itself
                if (phaserOn) {
                    phOffset += phSlide;
                    double a = std::fabs(phOffset);
                    int o = a <= 1023 ? int(a) : 1023;
                    phaser[phPos] = s;
                    s += phaser[(phPos - o) & 1023];
                    phPos = (phPos + 1) & 1023;
                }
                sample += s * env;
            }
            out[i] = quantise(sample / OVERSAMPLING * gain);
        }
        return i;
    }

    // jsfxr's output conversion (clamped, not wrapped), to int16; NaN (a 0-length envelope stage) -> 0.
    int16_t quantise(double s) const {
        if (s != s) return 0;
        if (bits == 16) {
            double v = std::floor(s * 32768);
            return int16_t(v >= 32768 ? 32767 : v < -32768 ? -32768 : v);
        }
        double half = double(1 << (bits - 1)), v = std::floor((s + 1) * half);   // 8 bits: jsfxr's 0..255
        v = v > 2 * half - 1 ? 2 * half - 1 : v < 0 ? 0 : v;
        return int16_t((int(v) - int(half)) * (1 << (16 - bits)));
    }
};

namespace {
constexpr uint8_t kWaves[26] = {0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16, 17, 18, 19, 20, 21, 50, 51, 52, 100};
template <size_t... I> constexpr std::array<XSound::Fn, sizeof...(I)> table(std::index_sequence<I...>) {
    return {&XSound::run<kWaves[I / 4], (I / 2 % 2) != 0, (I % 2) != 0>...};
}
constexpr auto kRun = table(std::make_index_sequence<26 * 4>{});
} // namespace

XSound::Fn XSound::pick() {
    int w = 0;
    while (w < 25 && kWaves[w] != p.waveType) w++;
    bool lpf = p.lpfFreq != 1, fla = flangerOffset != 0 || flangerSlide != 0;
    return kRun[size_t(w * 4 + lpf * 2 + fla)];
}

XSound* xsoundNew(const XSoundParams& p, int32_t seed) { return new XSound(p, seed); }
void xsoundDelete(XSound* x) { delete x; }
int xsoundRender(XSound* x, int16_t* out, int n) { return x->done ? 0 : x->fn(*x, out, n); }

void xsoundGenerate(const XSoundParams& p, int32_t seed, std::vector<int16_t>& pcm) {
    XSound* x = xsoundNew(p, seed);
    double secs = std::fmin(double(p.envelopeAttack) + p.envelopeSustain + p.envelopeDecay, kXSoundMaxSeconds);
    pcm.clear();
    if (secs > 0) pcm.reserve(size_t(secs * p.sampleRate) + 3);
    constexpr int kChunk = 4096;
    for (int got = kChunk; got == kChunk;) {
        size_t at = pcm.size();
        pcm.resize(at + kChunk);
        got = xsoundRender(x, pcm.data() + at, kChunk);
        pcm.resize(at + size_t(got));
    }
    xsoundDelete(x);
}

std::string readSoundParams(const Machine& m, uint32_t a, XSoundParams& p) {
    uint16_t flags = uint16_t(m.rd<16>(a)); a += 2;
    auto f = [&] { float v = m.rdF(a); a += 4; return v; };
    auto b = [&] { return uint8_t(m.rd<8>(a++)); };
    auto on = [&](int bit) { return (flags >> bit & 1) != 0; };
    auto bad = [](uint8_t t) { return "Invalid wave type value: " + std::to_string(t); };
    p.frequency = f(); p.envelopeSustain = f(); p.soundVolume = f();
    if (on(15)) {
        p.waveType = b();
        if (!validWave(p.waveType)) return bad(p.waveType);
        if (p.waveType == 100)
            for (int n = b(); n > 0; n--) {
                uint8_t t = b(), w = b();
                if (!validWave(t)) return bad(t);
                for (int i = 0; i < p.complexCount; i++)
                    if (p.complexType[i] == t) return "An item with the same key has already been added. Key: " + std::to_string(t);
                p.complexType[p.complexCount] = t;   // at most 26: a 27th valid type is always a duplicate
                p.complexWeight[p.complexCount++] = w;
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
    return "";
}

} // namespace c93
