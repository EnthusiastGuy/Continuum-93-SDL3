/*
 * PRISMFALL audio: chiptune sound effects for engine events and an original procedural music sequencer.
 * Every PLAY is its own voice, so effects, bass and lead all sound together. Volumes are peak levels
 * (plat_play): effects up to ~25%, music ~10% at the default settings, so a busy moment still fits.
 */

static Sfx snd_tmp;

/* MIDI note -> Hz x 100 */
static int snd_note_freq(int note)
{
    static const int oct4[12] = { 26163, 27718, 29366, 31113, 32963, 34923, 36999, 39200, 41530, 44000, 46616, 49388 };
    int o = note / 12 - 5, f = oct4[note % 12];       /* MIDI 60 = C4 */
    while (o > 0) { f *= 2; o--; }
    while (o < 0) { f /= 2; o++; }
    return f;
}

/* wave, Hz x100, sustain ms, decay ms, punch, slide Hz/s, duty, peak volume % (x 10/12 at sfx volume 10) */
static Sfx *snd_make(int wave, int freq, int sus, int dec, int punch, int slide, int duty, int vol)
{
    Sfx *s = &snd_tmp;
    memset(s, 0, sizeof(Sfx));
    s->wave = wave; s->freq = freq; s->sustain = sus; s->decay = dec; s->punch = punch;
    s->slide = slide; s->duty = duty; s->lpf = 1000;
    s->volume = vol * cfg.sfx_volume / 12;             /* /12: at full volume a busy moment still fits */
    return s;
}

static void snd_fx(int wave, int freq, int sus, int dec, int punch, int slide, int duty, int vol)
{
    plat_play(snd_make(wave, freq, sus, dec, punch, slide, duty, vol));
}

/* Notes waiting for their frame (arpeggios) */
#define SND_LATER 32
static Sfx snd_later[SND_LATER];
static int snd_later_wait[SND_LATER];   /* frames left; 0 = free slot */
static int snd_arp_done;                /* one arpeggio per frame: two fanfares at once clash and clip */
static int snd_dropped;                 /* a hard drop's thud this frame already covers its lock */

/* Arpeggio as real notes: MIDI note + iv[i] semitones, one every `frames` frames, each fading out as the next
   starts (no overlap, so the peak stays the note's); the last rings sus + dec ms */
static const unsigned char snd_major[10] = { 0, 4, 7, 12, 16, 19, 24, 28, 31, 36 };
static const unsigned char snd_penta[6] = { 0, 2, 4, 7, 9, 12 };

static void snd_arp(int wave, int note, const unsigned char *iv, int n, int frames, int sus, int dec, int duty, int vol)
{
    int step = frames * 50 / 3;                        /* ms */
    if (snd_arp_done) return;
    snd_arp_done = 1;
    for (int i = 0; i < n; i++)
    {
        int last = i == n - 1;
        Sfx *s = snd_make(wave, snd_note_freq(note + iv[i]), last ? sus : step / 2, last ? dec : step - step / 2, 0, 0, duty, vol);
        if (i == 0) { plat_play(s); continue; }
        for (int k = 0; k < SND_LATER; k++)
            if (!snd_later_wait[k]) { memcpy(&snd_later[k], s, sizeof(Sfx)); snd_later_wait[k] = i * frames; break; }
    }
}

void snd_ui(int which)
{
    switch (which)
    {
        case SNDUI_MOVE: snd_fx(3, 110000, 12, 30, 0, 0, 300, 18); break;
        case SNDUI_OK: snd_arp(3, 81, snd_major, 3, 2, 30, 80, 200, 26); break;
        case SNDUI_BACK: snd_fx(3, 66000, 25, 80, 0, -2000, 400, 24); break;
        case SNDUI_TOGGLE: snd_fx(5, 132000, 15, 50, 20, 0, 0, 30); break;
        case SNDUI_START: snd_arp(7, 69, snd_major, 7, 3, 120, 400, 1000, 34); break;
    }
}

/* ------------------------------------------------------------------------------------------ music */

/* Four original 32-step tracks: lead notes (0 = rest), and the chord root per 8-step bar */
static const unsigned char snd_lead[4][32] =
{
    /* NEON DRIFT: A minor, F, C, G - airy synthwave */
    { 69,0,72,0,76,0,74,72,  0,72,0,69,0,65,67,0,  64,0,67,0,72,0,71,67,  0,67,0,71,74,0,72,71 },
    /* ARCADE PULSE: C, Am, F, G - bright and bouncy */
    { 72,76,79,76,0,79,84,0,  81,79,76,0,72,0,76,79,  77,0,81,77,0,72,74,77,  79,0,74,0,71,74,79,0 },
    /* CRYSTAL CAVE: Em, C, D, Bm - sparse bells */
    { 76,0,0,79,0,83,0,0,  84,0,0,83,0,79,0,0,  78,0,0,81,0,86,0,83,  0,79,0,78,0,0,74,0 },
    /* OVERCLOCK: Dm, Bb, C, A - driving */
    { 74,74,0,77,74,0,81,79,  77,0,74,77,0,82,81,0,  79,0,76,79,0,84,82,79,  81,0,76,0,73,0,76,81 },
};
static const unsigned char snd_root[4][4] = { { 45, 41, 48, 43 }, { 48, 45, 41, 43 }, { 40, 36, 38, 35 }, { 38, 34, 36, 33 } };
static const unsigned char snd_tempo[4] = { 9, 7, 10, 6 };     /* frames per step */

static int snd_override = -2;           /* snd_music_set value; -2 = follow cfg.music_track */
static int snd_step, snd_wait, snd_last_track = -1;

void snd_music_set(int track) { snd_override = track; }

/* Effective track 0..3, or -1 for silence */
static int snd_track(void)
{
    int t = snd_override;
    if (t == -1) return -1;
    if (t < 1 || t > 4) t = cfg.music_track;
    if (t == 5) return -1;
    if (t >= 1 && t <= 4) return t - 1;
    switch (game.mode)                                 /* AUTO */
    {
        case MODE_CLASSIC: return 1;
        case MODE_MASTER: case MODE_SURVIVAL: case MODE_VS_CPU: case MODE_VS_2P: case MODE_SPRINT: return 3;
        case MODE_ZEN: case MODE_PRISM: return 2;
        case MODE_MARATHON: return game.state != GS_OVER && game.pl[0].level >= 10 ? 3 : 0;
    }
    return 0;
}

static void snd_music_note(int track, int note, int lead)
{
    Sfx *s = &snd_tmp;
    memset(s, 0, sizeof(Sfx));
    s->freq = snd_note_freq(note);
    s->lpf = 1000;
    s->volume = cfg.music_volume * 9 / 5;
    if (lead)
    {
        static const int wave[4] = { 4, 3, 0, 7 }, sus[4] = { 70, 45, 60, 55 }, dec[4] = { 140, 60, 360, 90 };
        s->wave = wave[track]; s->sustain = sus[track]; s->decay = dec[track];
        s->duty = track == 3 ? 1000 : 250;             /* saw: duty 1 (0 is a triangle) */
        if (track == 2) { s->vib_depth = 30; s->vib_speed = 300; s->volume = s->volume * 5 / 4; }
        if (track == 3) s->lpf = 450;
    }
    else
    {
        s->wave = 5; s->sustain = 90; s->decay = 70; s->punch = 20;
        s->volume = s->volume * 6 / 5;
    }
    plat_play(s);
}

static void snd_music_frame(void)
{
    int t = snd_track();
    if (t < 0) { snd_last_track = -1; return; }
    if (t != snd_last_track) { snd_last_track = t; snd_step = 0; snd_wait = 0; }
    if (--snd_wait > 0) return;

    /* tempo: faster with danger and level */
    int tempo = snd_tempo[t];
    if (game.state == GS_PLAYING)
    {
        Player *p = &game.pl[0];
        int d = p->danger;
        if (game.nplayers == 2 && game.pl[1].danger > d) d = game.pl[1].danger;
        if (d > 60) tempo--;
        if (d > 85) tempo--;
        if (game.mode != MODE_MASTER && p->level >= 15) tempo--;
        if (p->overdrive_timer > 0) tempo += 3;          /* overdrive: time slows, so does the music */
    }
    snd_wait = tempo < 4 ? 4 : tempo;

    int step = snd_step & 31, note = snd_lead[t][step];
    if (!(step & 1))                                   /* bass on the beat, alternating root and fifth */
    {
        int root = snd_root[t][step / 8];
        snd_music_note(t, (step & 2) ? root + 7 : root, 0);
    }
    if (note)
    {
        if ((snd_step / 32) % 4 == 3 && (step & 1)) note += 12;   /* every 4th pass: lift the lead */
        snd_music_note(t, note, 1);
    }
    snd_step++;
}

/* ------------------------------------------------------------------------------------------ effects */

static void snd_event(const Event *e)
{
    switch (e->type)
    {
        case EV_MOVE: snd_fx(3, 140000, 6, 18, 0, 0, 500, 10); break;
        case EV_ROTATE: snd_fx(3, 98000, 10, 35, 10, 3000, 250, 14); break;
        case EV_ROTATE_FAIL: snd_fx(3, 30000, 10, 30, 0, 0, 500, 10); break;
        case EV_SOFT: snd_fx(5, 22000, 10, 40, 0, -2000, 0, 16); break;
        case EV_HARDDROP: snd_fx(50, 12000 + e->a * 600, 20, 140, 60, -500, 0, 34); snd_dropped = 1; break;   /* pitched noise: a low thud */
        case EV_LOCK: if (!snd_dropped) snd_fx(5, 16000, 15, 60, 30, -1500, 0, 24); break;
        case EV_HOLD: snd_arp(0, 77, snd_major, 3, 1, 30, 60, 0, 22); break;
        case EV_CLEAR:
        {
            int lines = e->a, combo = e->c < 12 ? e->c : 12;           /* combos climb a semitone each */
            if (e->b & EVF_PERFECT) { snd_arp(4, 72, snd_major, 10, 5, 300, 600, 250, 40); break; }
            if (e->b & (EVF_TSPIN | EVF_SPIN)) { snd_arp(1, 84 + lines * 2, snd_penta, 6, 4, 80, 300, 300, 32); break; }
            if (lines <= 0) break;
            int base = (lines >= 4 ? 72 : lines == 3 ? 69 : lines == 2 ? 67 : 64) + combo;
            if (e->b & EVF_B2B) snd_arp(7, base, snd_major, 6, 3, 120, 360, 1000, 38);
            else if (lines >= 4) snd_arp(4, base, snd_major, 7, 4, 160, 420, 125, 38);
            else snd_arp(3, base, snd_major, lines + 1, 2, 60 + lines * 20, 200, 300, 28 + lines * 2);
            break;
        }
        case EV_LEVELUP: snd_arp(3, 72, snd_major, 7, 2, 80, 300, 250, 32); break;
        case EV_GARBAGE_IN: snd_fx(50, 12000, 60, 200, 40, 2000, 0, 30); break;
        case EV_ATTACK: snd_fx(7, 30000 + e->a * 6000, 40, 160, 30, 8000, 1000, 28); break;
        case EV_GEM:
        {
            if (e->a == CELL_GEM_BOMB) snd_fx(50, 20000, 80, 500, 80, -300, 0, 42);
            else if (e->a == CELL_GEM_LASER) snd_fx(7, 200000, 60, 300, 20, -5000, 1000, 30);
            else if (e->a == CELL_GEM_SLOW) snd_fx(0, 60000, 100, 500, 0, -900, 0, 34);
            else snd_arp(4, 84, snd_major, 4, 6, 60, 400, 200, 32);
            break;
        }
        case EV_OVERDRIVE_ON: snd_fx(7, 15000, 300, 500, 30, 1500, 1000, 40); break;
        case EV_OVERDRIVE_OFF: snd_fx(7, 90000, 200, 300, 0, -1500, 1000, 30); break;
        case EV_MISSION_DONE: snd_arp(4, 76, snd_major, 5, 6, 150, 400, 250, 38); break;
        case EV_MISSION_NEW: snd_fx(5, 88000, 40, 120, 0, 0, 0, 22); break;
        case EV_COUNTDOWN:
            if (e->a > 0) snd_fx(3, 88000, 80, 120, 20, 0, 500, 30);
            else snd_fx(3, 176000, 180, 300, 40, 0, 500, 36);
            break;
        case EV_TOPOUT: snd_fx(7, 44000, 500, 900, 20, -280, 1000, 34); break;
        case EV_WIN: snd_arp(4, 72, snd_major, 10, 8, 500, 900, 250, 42); break;
        case EV_DANGER: snd_fx(3, 30000, 120, 120, 0, 0, 500, 22); break;
    }
}

void snd_init(void)
{
    snd_override = -2;
    snd_step = 0;
    snd_wait = 0;
}

void snd_frame(void)
{
    for (int k = 0; k < SND_LATER; k++)
        if (snd_later_wait[k] && --snd_later_wait[k] == 0) plat_play(&snd_later[k]);
    for (int i = 0; i < event_count; i++) snd_event(&events[i]);
    snd_music_frame();
    snd_arp_done = 0;
    snd_dropped = 0;
}
