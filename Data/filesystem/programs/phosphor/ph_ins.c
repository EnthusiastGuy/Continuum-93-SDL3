/*
 * PHOSPHOR instrument editor: every XSound field of an instrument with a slider, the 32-slot list,
 * envelope and wave pictures, sfxr-style sound generators (pickup, laser, explosion, powerup, hit, jump,
 * blip), musical presets (bass, lead, pad, pluck, bell, kick, snare, hat, tom), randomize and mutate.
 * Normalised XSound fields are stored and shown x1000 ("0.250" = 250).
 */

enum { IK_INT, IK_MS, IK_K, IK_WAVE, IK_MODE, IK_RATE, IK_SEMI, IK_CENT, IK_PCT, IK_NAME };

typedef struct
{
    int f;                  /* PH_IF_* (-1: the name) */
    const char *name;
    int lo, hi, step, kind;
    const char *help;
} InsField;

#define INS_FIELDS 32
static const InsField ins_fields[INS_FIELDS] =
{
    { -1, "NAME", 0, 0, 0, IK_NAME, "ENTER TO TYPE A NAME (15 CHARACTERS)" },
    { PH_IF_WAVE, "WAVE", 0, 52, 1, IK_WAVE, "XSOUND WAVE TYPE (NOISE IS PITCHED; PINK AND GAUSS ARE NOT)" },
    { PH_IF_VOLUME, "VOLUME", 0, 64, 1, IK_INT, "DEFAULT NOTE VOLUME 00-40 (HEX IN THE PATTERN)" },
    { PH_IF_MODE, "MODE", 0, 1, 1, IK_MODE, "GATE: UNTIL THE NEXT EVENT. ONESHOT: OWN ENVELOPE" },
    { PH_IF_ATTACK, "ATTACK", 0, 5000, 5, IK_MS, "RISE TIME IN MS" },
    { PH_IF_SUSTAIN, "SUSTAIN", 0, 5000, 5, IK_MS, "HOLD TIME IN MS (ONESHOT ONLY; GATE HOLDS UNTIL THE NEXT EVENT)" },
    { PH_IF_DECAY, "DECAY", 0, 5000, 5, IK_MS, "RELEASE TIME IN MS AFTER THE HOLD" },
    { PH_IF_PUNCH, "PUNCH", 0, 1000, 10, IK_K, "EXTRA LOUDNESS AT THE START OF THE HOLD, FADING" },
    { PH_IF_MAXLEN, "MAX LEN", 10, 9990, 10, IK_MS, "LONGEST A GATE NOTE MAY HOLD (MS)" },
    { PH_IF_TRANSPOSE, "TRANSPOSE", -48, 48, 1, IK_SEMI, "SEMITONES ADDED TO EVERY NOTE" },
    { PH_IF_FINETUNE, "FINE TUNE", -100, 100, 1, IK_CENT, "CENTS ADDED TO EVERY NOTE" },
    { PH_IF_BITS, "BIT DEPTH", 1, 16, 1, IK_INT, "BIT CRUSH: 16 CLEAN, 1 HARSH" },
    { PH_IF_RATE, "RATE HZ", 8000, 48000, 1, IK_RATE, "LOWER RATES SOUND GRITTIER AND RENDER FASTER" },
    { PH_IF_DUTY, "DUTY", 0, 1000, 10, IK_K, "SQUARE: 0 = 50%, 0.5 = 25%. PULSE: HIGH PART. SAW: 0 TRIANGLE, 1 SAW" },
    { PH_IF_DUTY_RAMP, "DUTY SWEEP", -1000, 1000, 10, IK_K, "DUTY CHANGE OVER TIME" },
    { PH_IF_REPEAT, "REPEAT", 0, 1000, 10, IK_K, "RESTARTS PITCH EFFECTS PERIODICALLY (0 OFF)" },
    { PH_IF_SLIDE, "SLIDE", -9990, 9990, 10, IK_PCT, "PITCH CHANGE PER SECOND, IN % OF THE NOTE" },
    { PH_IF_DSLIDE, "SLIDE ACC", -9990, 9990, 10, IK_PCT, "CHANGE OF THE SLIDE PER SECOND, IN % OF THE NOTE" },
    { PH_IF_LIMIT, "PITCH CUT", 0, 1000, 10, IK_PCT, "THE SOUND ENDS WHEN ITS PITCH FALLS BELOW THIS % OF THE NOTE (0 OFF)" },
    { PH_IF_VIB_DEPTH, "VIB DEPTH", 0, 1000, 5, IK_K, "VIBRATO DEPTH (PERIOD MOVES BY +-DEPTH/2)" },
    { PH_IF_VIB_SPEED, "VIB SPEED", 0, 1000, 10, IK_K, "VIBRATO SPEED (0.300 = ABOUT 6 HZ AT 44.1K)" },
    { PH_IF_ARP_MOD, "ARP MOD", -1000, 1000, 10, IK_K, "ONE PITCH JUMP: + UP, - DOWN (0.745 = AN OCTAVE UP)" },
    { PH_IF_ARP_SPEED, "ARP SPEED", 0, 1000, 10, IK_K, "HOW SOON THE PITCH JUMPS (1.000 = NEVER)" },
    { PH_IF_LPF, "LOW-PASS", 0, 1000, 10, IK_K, "LOW-PASS CUTOFF (1.000 = OFF)" },
    { PH_IF_LPF_RAMP, "LP SWEEP", -1000, 1000, 10, IK_K, "CUTOFF CHANGE OVER TIME" },
    { PH_IF_LPF_RES, "LP RESO", 0, 1000, 10, IK_K, "LOW-PASS RESONANCE" },
    { PH_IF_HPF, "HIGH-PASS", 0, 1000, 10, IK_K, "HIGH-PASS CUTOFF (0 = OFF)" },
    { PH_IF_HPF_RAMP, "HP SWEEP", -1000, 1000, 10, IK_K, "HIGH-PASS CHANGE OVER TIME" },
    { PH_IF_FLANGER, "FLANGER", -1000, 1000, 10, IK_K, "FLANGER DELAY" },
    { PH_IF_FLANGER_RAMP, "FLANGE SWP", -1000, 1000, 5, IK_K, "FLANGER DELAY CHANGE PER SAMPLE" },
    { PH_IF_PHASER, "PHASER", -1000, 1000, 10, IK_K, "PHASER OFFSET" },
    { PH_IF_PHASER_SWEEP, "PHASE SWP", -1000, 1000, 5, IK_K, "PHASER OFFSET CHANGE PER SAMPLE" },
};

static const char *ins_gen_names[GEN_COUNT] =
{
    "PICKUP", "LASER", "BLAST", "POWERUP", "HIT", "JUMP", "BLIP",
    "BASS", "LEAD", "PAD", "PLUCK", "BELL", "KICK", "SNARE", "HAT", "TOM", "RANDOM", "MUTATE"
};

static const char *ins_wave_names[25] =
{
    "SINE", "CLIP SINE", "HALF SINE", "SQUARE", "PULSE", "TRIANGLE", "RAMP", "SAW", "REV SAW", "BREAKER",
    "TAN", "EXPONENT", "WAVEFOLD", "WHISTLE", "ORGAN", "FORMANT", "RING MOD", "LFO NOISE", "WARP SINE",
    "FRACT SAW", "DETUNED", "PHASE DIST", "NOISE", "PINK NOISE", "GAUSS NOISE"
};

static const int ins_rates[7] = { 8000, 11025, 16000, 22050, 32000, 44100, 48000 };

static int ins_sel = 1, ins_gen = -1, ins_prev_t, ins_prev_pending, ins_last_note = -1;
static PhInst ins_clip;
static int ins_clip_ok;

const char *ins_wave_name(int w)
{
    if (w >= 0 && w <= 21) return ins_wave_names[w];
    if (w >= 50 && w <= 52) return ins_wave_names[22 + w - 50];
    return "?";
}

void ins_init(void) { }

static PhInst *ins_cur(void) { return &song.inst[cur_inst]; }

static void ins_changed(void)
{
    ins_cur()->dirty = 1;
    modified = 1;
    if (opt.autoprev) ins_prev_pending = 1;
}

/* value text of a field */
static void ins_value(const InsField *d, int v, char *o)
{
    int a = v < 0 ? -v : v;
    o[0] = 0;
    switch (d->kind)
    {
        case IK_INT: fmt_dec(o, v, 1); if (d->f == PH_IF_VOLUME) { strcat(o, " ("); fmt_hex(o + strlen(o), v, 2); strcat(o, ")"); } break;
        case IK_MS: fmt_dec(o, v, 1); strcat(o, "MS"); break;
        case IK_WAVE: strcpy(o, ins_wave_name(v)); break;
        case IK_MODE: strcpy(o, v ? "ONESHOT" : "GATE"); break;
        case IK_RATE: fmt_dec(o, v, 1); break;
        case IK_SEMI: if (v > 0) strcpy(o, "+"); fmt_dec(o + strlen(o), v, 1); break;
        case IK_CENT: if (v > 0) strcpy(o, "+"); fmt_dec(o + strlen(o), v, 1); strcat(o, "C"); break;
        case IK_PCT:
            if (v < 0) strcpy(o, "-"); else if (d->f != PH_IF_LIMIT && v > 0) strcpy(o, "+");
            fmt_dec(o + strlen(o), a / 10, 1);
            strcat(o, "%");
            if (d->f != PH_IF_LIMIT) strcat(o, "/S");
            break;
        case IK_K:
            if (v < 0) strcpy(o, "-");
            fmt_dec(o + strlen(o), a / 1000, 1);
            strcat(o, ".");
            fmt_dec(o + strlen(o), a % 1000, 3);
            break;
    }
}

static int ins_wave_step(int w, int d)
{
    do
    {
        w += d;
        if (w > 52) w = 0;
        if (w < 0) w = 52;
    } while (!ph_wave_valid(w));
    return w;
}

static void ins_adjust(const InsField *d, int dir)
{
    int *v, i, step;
    if (d->f < 0) return;
    v = &ins_cur()->f[d->f];
    if (d->kind == IK_WAVE) *v = ins_wave_step(*v, dir);
    else if (d->kind == IK_RATE)
    {
        for (i = 0; i < 6 && ins_rates[i] < *v; i++)
            ;
        i = iclamp(i + dir, 0, 6);
        *v = ins_rates[i];
    }
    else
    {
        step = d->step;
        if (in_shift()) step *= 10;
        if (in_ctrl()) step = 1;
        *v = iclamp(*v + dir * step, d->lo, d->hi);
    }
    ins_changed();
}

/* ------------------------------------------------------------------------------------------ generators */

static void ins_base(PhInst *in, const char *name, int wave, int mode)
{
    char keep[16];
    strcpy(keep, in->name);
    ph_inst_default(in);
    strcpy(in->name, name);
    in->f[PH_IF_WAVE] = wave;
    in->f[PH_IF_MODE] = mode;
    in->f[PH_IF_ATTACK] = 0;
}

void ins_generate(PhInst *in, int kind)
{
    int *f = in->f, i;
    static const int sfx_waves[4] = { 3, 7, 0, 4 };
    switch (kind)
    {
        case GEN_PICKUP:
            ins_base(in, "PICKUP", rnd(2) ? 3 : 4, PH_MODE_ONESHOT);
            f[PH_IF_SUSTAIN] = rnd_range(20, 90); f[PH_IF_DECAY] = rnd_range(100, 300); f[PH_IF_PUNCH] = rnd_range(300, 600);
            f[PH_IF_ARP_MOD] = rnd_range(300, 600); f[PH_IF_ARP_SPEED] = rnd_range(450, 700); f[PH_IF_DUTY] = rnd(500);
            f[PH_IF_TRANSPOSE] = 12;
            break;
        case GEN_LASER:
            ins_base(in, "LASER", sfx_waves[rnd(3)], PH_MODE_ONESHOT);
            if (f[PH_IF_WAVE] == 7) f[PH_IF_DUTY] = 1000;
            f[PH_IF_SUSTAIN] = rnd_range(30, 120); f[PH_IF_DECAY] = rnd_range(80, 300); f[PH_IF_PUNCH] = rnd(300);
            f[PH_IF_SLIDE] = -rnd_range(1500, 4000); f[PH_IF_DSLIDE] = rnd(2) ? rnd_range(0, 3000) : 0;
            f[PH_IF_LIMIT] = rnd_range(100, 400); if (f[PH_IF_WAVE] != 7) f[PH_IF_DUTY] = rnd(600); f[PH_IF_DUTY_RAMP] = rnd_range(-200, 200);
            f[PH_IF_TRANSPOSE] = rnd_range(12, 24);
            if (rnd(3) == 0) { f[PH_IF_PHASER] = rnd_range(100, 300); f[PH_IF_PHASER_SWEEP] = -rnd(150); }
            if (rnd(2)) f[PH_IF_HPF] = rnd(300);
            break;
        case GEN_EXPLOSION:
            ins_base(in, "BLAST", 50, PH_MODE_ONESHOT);
            f[PH_IF_SUSTAIN] = rnd_range(100, 300); f[PH_IF_DECAY] = rnd_range(300, 900); f[PH_IF_PUNCH] = rnd_range(200, 700);
            f[PH_IF_TRANSPOSE] = -rnd_range(12, 24); f[PH_IF_SLIDE] = -rnd(600);
            f[PH_IF_LPF] = rnd_range(300, 800); f[PH_IF_LPF_RAMP] = -rnd_range(50, 300); f[PH_IF_LPF_RES] = rnd(400);
            if (rnd(2)) { f[PH_IF_REPEAT] = rnd_range(300, 600); }
            if (rnd(2)) { f[PH_IF_PHASER] = rnd_range(-300, 300); f[PH_IF_PHASER_SWEEP] = -rnd(300); }
            f[PH_IF_VOLUME] = 56;
            break;
        case GEN_POWERUP:
            ins_base(in, "POWERUP", rnd(2) ? 3 : 7, PH_MODE_ONESHOT);
            f[PH_IF_SUSTAIN] = rnd_range(150, 300); f[PH_IF_DECAY] = rnd_range(150, 400);
            f[PH_IF_SLIDE] = rnd_range(400, 1500);
            if (rnd(2)) f[PH_IF_REPEAT] = rnd_range(400, 700);
            else { f[PH_IF_VIB_DEPTH] = rnd_range(20, 80); f[PH_IF_VIB_SPEED] = rnd_range(300, 600); }
            f[PH_IF_DUTY] = rnd_range(200, 600);
            break;
        case GEN_HIT:
            ins_base(in, "HIT", rnd(3) == 0 ? 50 : rnd(2) ? 3 : 7, PH_MODE_ONESHOT);
            f[PH_IF_SUSTAIN] = rnd_range(10, 60); f[PH_IF_DECAY] = rnd_range(80, 220); f[PH_IF_PUNCH] = rnd(400);
            f[PH_IF_SLIDE] = -rnd_range(1500, 4000); f[PH_IF_LIMIT] = 200;
            if (rnd(2)) f[PH_IF_HPF] = rnd_range(50, 300);
            f[PH_IF_TRANSPOSE] = rnd_range(-12, 0);
            break;
        case GEN_JUMP:
            ins_base(in, "JUMP", 4, PH_MODE_ONESHOT);
            f[PH_IF_DUTY] = rnd_range(150, 500); f[PH_IF_SUSTAIN] = rnd_range(50, 150); f[PH_IF_DECAY] = rnd_range(100, 250);
            f[PH_IF_SLIDE] = rnd_range(800, 2500);
            if (rnd(2)) f[PH_IF_HPF] = rnd(300);
            if (rnd(2)) f[PH_IF_LPF] = rnd_range(500, 1000);
            break;
        case GEN_BLIP:
            ins_base(in, "BLIP", rnd(2) ? 3 : 0, PH_MODE_ONESHOT);
            f[PH_IF_DUTY] = rnd_range(100, 500); f[PH_IF_SUSTAIN] = rnd_range(20, 70); f[PH_IF_DECAY] = rnd_range(30, 90);
            f[PH_IF_HPF] = 100; f[PH_IF_TRANSPOSE] = 12;
            break;
        case GEN_BASS:
            ins_base(in, "BASS", rnd(2) ? 4 : 5, PH_MODE_GATE);
            f[PH_IF_DUTY] = rnd_range(200, 350); f[PH_IF_ATTACK] = 2; f[PH_IF_DECAY] = rnd_range(40, 90);
            f[PH_IF_LPF] = rnd_range(350, 600); f[PH_IF_LPF_RES] = rnd_range(100, 400); f[PH_IF_PUNCH] = rnd_range(100, 300);
            f[PH_IF_TRANSPOSE] = -12; f[PH_IF_VOLUME] = 56;
            break;
        case GEN_LEAD:
            ins_base(in, "LEAD", rnd(3) ? 4 : 7, PH_MODE_GATE);
            f[PH_IF_DUTY] = rnd_range(150, 500); f[PH_IF_ATTACK] = rnd_range(2, 15); f[PH_IF_DECAY] = rnd_range(80, 200);
            f[PH_IF_VIB_DEPTH] = rnd_range(10, 35); f[PH_IF_VIB_SPEED] = rnd_range(220, 320);
            if (f[PH_IF_WAVE] == 7) { f[PH_IF_DUTY] = 1000; f[PH_IF_LPF] = rnd_range(500, 800); }
            f[PH_IF_VOLUME] = 44;
            break;
        case GEN_PAD:
            ins_base(in, "PAD", rnd(2) ? 20 : 7, PH_MODE_GATE);
            f[PH_IF_ATTACK] = rnd_range(250, 700); f[PH_IF_DECAY] = rnd_range(500, 1200); f[PH_IF_MAXLEN] = 4000;
            f[PH_IF_LPF] = rnd_range(300, 600); f[PH_IF_LPF_RES] = rnd(300);
            f[PH_IF_VIB_DEPTH] = rnd_range(5, 15); f[PH_IF_VIB_SPEED] = rnd_range(150, 250);
            if (rnd(2)) f[PH_IF_FLANGER] = rnd_range(100, 250);
            if (f[PH_IF_WAVE] == 7) f[PH_IF_DUTY] = 1000;
            f[PH_IF_RATE] = 22050; f[PH_IF_VOLUME] = 34;
            break;
        case GEN_PLUCK:
            ins_base(in, "PLUCK", rnd(2) ? 7 : 4, PH_MODE_ONESHOT);
            f[PH_IF_SUSTAIN] = 0; f[PH_IF_DECAY] = rnd_range(180, 450); f[PH_IF_PUNCH] = rnd_range(300, 600);
            f[PH_IF_LPF] = rnd_range(600, 900); f[PH_IF_LPF_RAMP] = -rnd_range(50, 200); f[PH_IF_DUTY] = f[PH_IF_WAVE] == 7 ? 1000 : rnd_range(200, 500);
            break;
        case GEN_BELL:
            ins_base(in, "BELL", rnd(2) ? 0 : 14, PH_MODE_ONESHOT);
            f[PH_IF_SUSTAIN] = 5; f[PH_IF_DECAY] = rnd_range(700, 1400); f[PH_IF_PUNCH] = rnd_range(200, 500);
            f[PH_IF_TRANSPOSE] = 12; f[PH_IF_VIB_DEPTH] = rnd(10); f[PH_IF_VIB_SPEED] = 300; f[PH_IF_RATE] = 22050;
            break;
        case GEN_KICK:
            ins_base(in, "KICK", 0, PH_MODE_ONESHOT);
            f[PH_IF_SUSTAIN] = rnd_range(15, 40); f[PH_IF_DECAY] = rnd_range(120, 220); f[PH_IF_PUNCH] = rnd_range(500, 800);
            f[PH_IF_SLIDE] = -rnd_range(2000, 3000); f[PH_IF_TRANSPOSE] = 12;
            f[PH_IF_VOLUME] = 60;
            break;
        case GEN_SNARE:
            ins_base(in, "SNARE", 50, PH_MODE_ONESHOT);
            f[PH_IF_SUSTAIN] = rnd_range(10, 30); f[PH_IF_DECAY] = rnd_range(110, 200); f[PH_IF_PUNCH] = rnd_range(200, 500);
            f[PH_IF_HPF] = rnd_range(150, 300); f[PH_IF_LPF] = rnd_range(700, 950); f[PH_IF_VOLUME] = 46; f[PH_IF_TRANSPOSE] = 12;
            break;
        case GEN_HAT:
            ins_base(in, "HAT", 50, PH_MODE_ONESHOT);
            f[PH_IF_SUSTAIN] = rnd_range(2, 10); f[PH_IF_DECAY] = rnd_range(25, 70);
            f[PH_IF_HPF] = rnd_range(550, 800); f[PH_IF_VOLUME] = 30; f[PH_IF_TRANSPOSE] = 36;
            break;
        case GEN_TOM:
            ins_base(in, "TOM", rnd(2) ? 5 : 0, PH_MODE_ONESHOT);
            f[PH_IF_SUSTAIN] = rnd_range(20, 40); f[PH_IF_DECAY] = rnd_range(180, 300); f[PH_IF_PUNCH] = rnd_range(300, 500);
            f[PH_IF_SLIDE] = -rnd_range(800, 1500); f[PH_IF_VOLUME] = 52;
            break;
        case GEN_RANDOM:
            ins_base(in, "RANDOM", ins_wave_step(rnd(22), 1), rnd(2));
            f[PH_IF_ATTACK] = rnd(3) ? rnd(40) : rnd(400); f[PH_IF_SUSTAIN] = rnd_range(20, 400); f[PH_IF_DECAY] = rnd_range(40, 800);
            f[PH_IF_PUNCH] = rnd(600); f[PH_IF_DUTY] = rnd(1000); f[PH_IF_DUTY_RAMP] = rnd(3) ? 0 : rnd_range(-500, 500);
            f[PH_IF_SLIDE] = rnd(2) ? 0 : rnd_range(-3000, 3000); f[PH_IF_DSLIDE] = rnd(4) ? 0 : rnd_range(-2000, 2000);
            f[PH_IF_VIB_DEPTH] = rnd(3) ? 0 : rnd(150); f[PH_IF_VIB_SPEED] = rnd(800);
            f[PH_IF_ARP_MOD] = rnd(3) ? 0 : rnd_range(-500, 500); f[PH_IF_ARP_SPEED] = rnd(1000);
            f[PH_IF_REPEAT] = rnd(4) ? 0 : rnd_range(200, 800);
            f[PH_IF_LPF] = rnd(2) ? 1000 : rnd_range(200, 1000); f[PH_IF_LPF_RAMP] = rnd(3) ? 0 : rnd_range(-300, 300);
            f[PH_IF_LPF_RES] = rnd(500); f[PH_IF_HPF] = rnd(3) ? 0 : rnd(400);
            f[PH_IF_FLANGER] = rnd(4) ? 0 : rnd_range(-300, 300); f[PH_IF_PHASER] = rnd(4) ? 0 : rnd_range(-300, 300);
            f[PH_IF_PHASER_SWEEP] = rnd(4) ? 0 : rnd_range(-100, 100);
            break;
        case GEN_MUTATE:
            for (i = PH_IF_PUNCH; i <= PH_IF_HPF_RAMP; i++)
            {
                if (i == PH_IF_TRANSPOSE || i == PH_IF_FINETUNE || i == PH_IF_LIMIT) continue;
                if (rnd(2)) f[i] += rnd_range(-50, 50);
            }
            f[PH_IF_ATTACK] = iclamp(f[PH_IF_ATTACK] + rnd_range(-10, 10), 0, 5000);
            f[PH_IF_DECAY] = iclamp(f[PH_IF_DECAY] + rnd_range(-30, 30), 0, 5000);
            for (i = 1; i < INS_FIELDS; i++) if (ins_fields[i].kind == IK_K) f[ins_fields[i].f] = iclamp(f[ins_fields[i].f], ins_fields[i].lo, ins_fields[i].hi);
            f[PH_IF_LPF] = iclamp(f[PH_IF_LPF], 0, 1000);
            break;
    }
    in->dirty = 1;
}

static void ins_apply_gen(int g)
{
    ins_gen = (g + GEN_COUNT) % GEN_COUNT;
    ins_generate(ins_cur(), ins_gen);
    ins_changed();
    ins_prev_pending = 1;
    ui_msg(ins_gen_names[ins_gen]);
}

static void ins_preview(void)
{
    int note = ins_last_note >= 0 ? ins_last_note : opt.octave * 12;
    ui_preview(note);
    ins_prev_t = 0;
    ins_prev_pending = 0;
}

/* ------------------------------------------------------------------------------------------ input */

#define INS_FX 136
#define INS_FY 22
#define INS_RH 9
#define INS_COLW 172

static void ins_field_pos(int i, int *x, int *y)
{
    *x = INS_FX + (i / 16) * INS_COLW;
    *y = INS_FY + (i % 16) * INS_RH;
}

void ins_tick(void)
{
    int semi, i, x, y, v;
    const InsField *d = &ins_fields[ins_sel];
    ins_prev_t++;
    if (ins_prev_pending && ins_prev_t > 8) ins_preview();

    /* mouse: list, fields, sliders, generators */
    for (i = 1; i <= PH_MAX_INST; i++) if (ui_click(6, 16 + i * 7, 120, 7)) cur_inst = i;
    for (i = 0; i < INS_FIELDS; i++)
    {
        ins_field_pos(i, &x, &y);
        if (ui_click(x, y - 1, INS_COLW - 4, INS_RH)) ins_sel = i;
        if ((mouse_hit || mouse_drag) && ins_sel == i && ins_fields[i].f >= 0 && ui_in(x + 114, y - 1, 52, INS_RH)
            && ins_fields[i].kind != IK_WAVE && ins_fields[i].kind != IK_RATE)
        {
            v = ins_fields[i].lo + (mouse_x - x - 114) * (ins_fields[i].hi - ins_fields[i].lo) / 50;
            v = iclamp(v, ins_fields[i].lo, ins_fields[i].hi);
            if (v != ins_cur()->f[ins_fields[i].f]) { ins_cur()->f[ins_fields[i].f] = v; ins_changed(); }
        }
        if (ins_sel == i && mouse_hit && ins_fields[i].kind == IK_WAVE && ui_in(x + 68, y - 1, 44, INS_RH)) ins_adjust(&ins_fields[i], 1);
    }
    for (i = 0; i < GEN_COUNT; i++)
        if (ui_click(INS_FX + (i % 9) * 38, 178 + (i / 9) * 11, 36, 10)) ins_apply_gen(i);

    if (in_ctrl())
    {
        if (in_hit('G')) ins_apply_gen(in_shift() ? ins_gen - 1 : ins_gen + 1);
        if (in_hit('R')) ins_apply_gen(GEN_RANDOM);
        if (in_hit('M')) ins_apply_gen(GEN_MUTATE);
        if (in_hit('C')) { ins_clip = *ins_cur(); ins_clip_ok = 1; ui_msg("INSTRUMENT COPIED"); }
        if (in_hit('V') && ins_clip_ok) { *ins_cur() = ins_clip; ins_changed(); ui_msg("INSTRUMENT PASTED"); }
        if (in_hit(KEY_LEFT)) cur_inst = cur_inst > 1 ? cur_inst - 1 : PH_MAX_INST;
        if (in_hit(KEY_RIGHT)) cur_inst = cur_inst < PH_MAX_INST ? cur_inst + 1 : 1;
        if (in_hit(KEY_UP)) opt.octave = iclamp(opt.octave + 1, 0, 7);
        if (in_hit(KEY_DOWN)) opt.octave = iclamp(opt.octave - 1, 0, 7);
        return;
    }
    if (in_hit(KEY_UP)) ins_sel = (ins_sel + INS_FIELDS - 1) % INS_FIELDS;
    if (in_hit(KEY_DOWN)) ins_sel = (ins_sel + 1) % INS_FIELDS;
    if (in_hit(KEY_TAB)) ins_sel = (ins_sel + 16) % INS_FIELDS;
    if (in_hit(KEY_LEFT)) ins_adjust(d, -1);
    if (in_hit(KEY_RIGHT)) ins_adjust(d, 1);
    if (in_hit(KEY_PGUP)) cur_inst = cur_inst > 1 ? cur_inst - 1 : PH_MAX_INST;
    if (in_hit(KEY_PGDN)) cur_inst = cur_inst < PH_MAX_INST ? cur_inst + 1 : 1;
    if (in_hit(KEY_ESC)) ui_go(SC_PATTERN);
    if (in_hit(KEY_ENTER))
    {
        if (d->kind == IK_NAME) te_begin(ins_cur()->name, 15, 1);
        else ins_preview();
    }
    if (in_hit(KEY_SPACE) && !ph.state) ins_preview();
    semi = in_piano();
    if (semi >= 0 && opt.octave * 12 + semi < PH_NOTES)
    {
        ins_last_note = opt.octave * 12 + semi;
        ui_preview(ins_last_note);
    }
}

/* ------------------------------------------------------------------------------------------ drawing */

static void ins_draw_envelope(int x, int y, int w, int h)
{
    PhInst *in = ins_cur();
    int a = in->f[PH_IF_ATTACK], s = in->f[PH_IF_MODE] ? in->f[PH_IF_SUSTAIN] : 300, dcy = in->f[PH_IF_DECAY];
    int total = a + s + dcy, x1, x2, x3, top = y + 13, bot = y + h - 2, pk = top - in->f[PH_IF_PUNCH] * 6 / 1000;
    if (total < 1) total = 1;
    x1 = x + 2 + a * (w - 4) / total;
    x2 = x1 + s * (w - 4) / total;
    x3 = x + w - 2;
    gx_rect(x, y, w, h, K_SHADOW);
    gx_rect(x, bot, w, 1, K_FAINT);
    c93_line(PAGE, x + 2, bot, x1, top, K_NOTE);
    c93_line(PAGE, x1, pk, x2, top, in->f[PH_IF_MODE] ? K_NOTE : K_DIM);
    c93_line(PAGE, x2, top, x3, bot, K_NOTE);
    gx_text3(x + 3, y + 2, K_DIM, in->f[PH_IF_MODE] ? "ONESHOT" : "GATE: HOLDS TO NEXT NOTE");
}

static void ins_draw_wave(int x, int y, int w, int h)
{
    PhInst *in = ins_cur();
    int i, s, yy, prev = 0, mid = y + h / 2, wv = in->f[PH_IF_WAVE];
    gx_rect(x, y, w, h, K_SHADOW);
    gx_rect(x, mid, w, 1, K_FAINT);
    for (i = 0; i < w; i++)
    {
        int ph8 = (i * 512 / w) & 255, dy = in->f[PH_IF_DUTY];
        s = vis_wave(wv, ph8);
        if (wv == 3) s = ph8 < (500 - dy / 2) * 256 / 1000 ? 60 : -60;            /* +-0.5, high 0.5 - duty/2 */
        if (wv == 4) s = ph8 < dy * 256 / 1000 ? 60 : -60;
        if (wv == 7) { int pk = (500 - dy / 2) * 256 / 1000; s = ph8 < pk ? (pk ? ph8 * 254 / pk - 127 : 127) : 127 - (ph8 - pk) * 254 / (256 - pk); }
        yy = mid - s * (h / 2 - 2) / 128;
        vis_span(x + i, i ? prev : yy, yy, K_GLOW + 15);
        prev = yy;
    }
    gx_text3(x + 3, y + 2, K_DIM, ins_wave_name(wv));
}

void ins_draw(void)
{
    int i, x, y, v, lo, hi, sx, w, c;
    char t[40];
    PhInst *in = ins_cur();
    const InsField *d;

    gx_rect(0, 12, SCR_W, 247, K_BG);

    /* instrument list */
    gx_panel(4, 18, 124, 236, "INSTRUMENTS");
    for (i = 1; i <= PH_MAX_INST; i++)
    {
        y = 16 + i * 7;
        fmt_hex(t, i, 2);
        strcat(t, " ");
        strcat(t, song.inst[i].name[0] ? song.inst[i].name : "-");
        if (i == cur_inst) gx_rect(6, y - 1, 120, 7, K_SEL);
        gx_text3(10, y, i == cur_inst ? K_INST : song.inst[i].name[0] ? K_TEXT : K_FAINT, t);
    }

    /* fields */
    gx_panel(132, 18, 344, 150, "");
    strcpy(t, "INSTRUMENT ");
    fmt_hex(t + strlen(t), cur_inst, 2);
    gx_rect(136, 15, gx_w3(t) + 6, 7, K_PANEL2);
    gx_text3(139, 16, K_INST, t);
    for (i = 0; i < INS_FIELDS; i++)
    {
        d = &ins_fields[i];
        ins_field_pos(i, &x, &y);
        if (i == ins_sel) gx_rect(x - 2, y - 1, INS_COLW - 4, INS_RH, K_SEL);
        gx_text5(x, y, i == ins_sel ? K_HI : K_DIM, d->name);
        if (d->kind == IK_NAME)
        {
            te_draw(x + 68, y, K_INST, in->name, 1);
            continue;
        }
        v = in->f[d->f];
        ins_value(d, v, t);
        gx_text5(x + 68, y, i == ins_sel ? K_HI : K_TEXT, t);
        if (d->kind == IK_WAVE || d->kind == IK_MODE || d->kind == IK_NAME) continue;
        /* slider: centred for signed ranges */
        sx = x + 114;
        w = 50;
        lo = d->lo; hi = d->hi;
        if (d->kind == IK_RATE) { lo = 8000; hi = 48000; }
        gx_rect(sx, y + 3, w, 1, K_FAINT);
        c = i == ins_sel ? K_FX : K_EDGE2;
        if (lo < 0)
        {
            int z = sx + w / 2, p = sx + (v - lo) * w / (hi - lo);
            gx_rect(z, y + 1, 1, 5, K_FAINT);
            if (p >= z) gx_rect(z, y + 2, p - z + 1, 3, c); else gx_rect(p, y + 2, z - p, 3, c);
        }
        else gx_rect(sx, y + 2, (v - lo) * w / (hi - lo > 0 ? hi - lo : 1) + 1, 3, c);
    }

    /* generators */
    gx_panel(132, 174, 344, 26, "GENERATE  (CTRL+G CYCLES)");
    for (i = 0; i < GEN_COUNT; i++)
    {
        x = INS_FX + (i % 9) * 38;
        y = 178 + (i / 9) * 11;
        c = i == ins_gen ? K_CUR : i >= GEN_RANDOM ? K_PANEL2 : i >= GEN_BASS ? K_BEAT : K_BAR;
        gx_rect(x, y, 36, 10, c);
        if (ui_in(x, y, 36, 10)) gx_frame(x, y, 36, 10, K_EDGE2);
        gx_text3(x + 18 - gx_w3(ins_gen_names[i]) / 2, y + 3, i == ins_gen ? K_CURTXT : K_TEXT, ins_gen_names[i]);
    }

    /* pictures */
    gx_panel(132, 206, 170, 48, "ENVELOPE");
    ins_draw_envelope(134, 209, 166, 43);
    gx_panel(306, 206, 170, 48, "WAVE");
    ins_draw_wave(308, 209, 166, 43);

    ui_statusbar(ins_fields[ins_sel].help);
}
