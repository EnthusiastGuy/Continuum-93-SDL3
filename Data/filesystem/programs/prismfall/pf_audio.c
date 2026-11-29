/*
 * PRISMFALL audio: chiptune sound effects for engine events and an original procedural music sequencer.
 * Only one sound can start per frame (plat_play keeps the highest priority), so music notes are short,
 * lead and bass alternate on the steps, and a note that loses its frame to an effect waits one frame.
 */

/* Priorities: music 0, ui/move 1..3, lock 4, clears 6..9, big moments 10+ */
enum { PR_MUSIC = 0, PR_TICK = 1, PR_ROT = 2, PR_UI = 3, PR_LOCK = 4, PR_EVENT = 6, PR_CLEAR = 8, PR_BIG = 10, PR_TOP = 12 };

static Sfx snd_tmp;
static int snd_played;                  /* an effect was queued this frame: music waits */

/* MIDI note -> Hz x 100 */
static int snd_note_freq(int note)
{
    static const int oct4[12] = { 26163, 27718, 29366, 31113, 32963, 34923, 36999, 39200, 41530, 44000, 46616, 49388 };
    int o = note / 12 - 5, f = oct4[note % 12];       /* MIDI 60 = C4 */
    while (o > 0) { f *= 2; o--; }
    while (o < 0) { f /= 2; o++; }
    return f;
}

/* wave, Hz x100, sustain, decay, punch, slide Hz/s, arp mod, arp speed, duty, volume */
static void snd_fx(int wave, int freq, int sus, int dec, int punch, int slide, int arp_mod, int arp_speed, int duty, int vol, int prio)
{
    Sfx *s = &snd_tmp;
    memset(s, 0, sizeof(Sfx));
    s->wave = wave; s->freq = freq; s->sustain = sus; s->attack = 0; s->decay = dec; s->punch = punch;
    s->slide = slide; s->arp_mod = arp_mod; s->arp_speed = arp_speed; s->duty = duty; s->lpf = 1000;
    s->volume = vol * cfg.sfx_volume / 10;
    if (s->volume <= 0) return;
    plat_play(s, prio);
    snd_played = 1;
}

void snd_ui(int which)
{
    switch (which)
    {
        case SNDUI_MOVE: snd_fx(3, 110000, 12, 30, 0, 0, 0, 0, 300, 18, PR_UI); break;
        case SNDUI_OK: snd_fx(3, 88000, 30, 80, 30, 0, -160, 700, 200, 26, PR_UI); break;
        case SNDUI_BACK: snd_fx(3, 66000, 25, 80, 0, -2000, 0, 0, 400, 24, PR_UI); break;
        case SNDUI_TOGGLE: snd_fx(5, 132000, 15, 50, 20, 0, 0, 0, 0, 30, PR_UI); break;
        case SNDUI_START: snd_fx(7, 44000, 120, 400, 40, 1500, -160, 640, 0, 34, PR_BIG); break;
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
static int snd_step, snd_wait, snd_pending_note, snd_pending_lead, snd_last_track = -1;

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
    s->volume = cfg.music_volume * 3;
    if (lead)
    {
        static const int wave[4] = { 4, 3, 0, 7 }, sus[4] = { 70, 45, 60, 55 }, dec[4] = { 140, 60, 360, 90 };
        s->wave = wave[track]; s->sustain = sus[track]; s->decay = dec[track];
        s->duty = 250;
        if (track == 2) { s->vib_depth = 30; s->vib_speed = 300; s->volume = s->volume * 5 / 4; }
        if (track == 3) s->lpf = 450;
    }
    else
    {
        s->wave = 5; s->sustain = 90; s->decay = 70; s->punch = 20;
        s->volume = s->volume * 6 / 5;
    }
    if (s->volume > 0) plat_play(s, PR_MUSIC);
}

static void snd_music_frame(void)
{
    int t = snd_track();
    if (t < 0) { snd_last_track = -1; return; }
    if (t != snd_last_track) { snd_last_track = t; snd_step = 0; snd_wait = 0; snd_pending_note = 0; }

    if (snd_pending_note && !snd_played)               /* a note that lost its frame to an effect */
    {
        snd_music_note(t, snd_pending_note, snd_pending_lead);
        snd_pending_note = 0;
    }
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

    int step = snd_step & 31;
    int note = snd_lead[t][step], lead = 1;
    if (!note)
    {
        int root = snd_root[t][step / 8];
        note = (step & 2) ? root + 7 : root;             /* bass alternates root and fifth */
        lead = 0;
    }
    if ((snd_step / 32) % 4 == 3 && lead && (step & 1)) note += 12;   /* every 4th pass: lift the lead */
    snd_step++;
    if (snd_played) { snd_pending_note = note; snd_pending_lead = lead; }
    else snd_music_note(t, note, lead);
}

/* ------------------------------------------------------------------------------------------ effects */

static void snd_event(const Event *e)
{
    switch (e->type)
    {
        case EV_MOVE: snd_fx(3, 140000, 6, 18, 0, 0, 0, 0, 500, 10, PR_TICK); break;
        case EV_ROTATE: snd_fx(3, 98000, 10, 35, 10, 3000, 0, 0, 250, 14, PR_ROT); break;
        case EV_ROTATE_FAIL: snd_fx(3, 30000, 10, 30, 0, 0, 0, 0, 500, 10, PR_ROT); break;
        case EV_SOFT: snd_fx(5, 22000, 10, 40, 0, -2000, 0, 0, 0, 16, PR_TICK); break;
        case EV_HARDDROP: snd_fx(50, 9000 + e->a * 400, 20, 140, 60, -3000, 0, 0, 0, 34, PR_LOCK); break;
        case EV_LOCK: snd_fx(5, 16000, 15, 60, 30, -1500, 0, 0, 0, 24, PR_LOCK - 1); break;
        case EV_HOLD: snd_fx(0, 70000, 30, 60, 0, 5000, -160, 800, 0, 22, PR_ROT); break;
        case EV_CLEAR:
        {
            int lines = e->a, combo = e->c;
            if (e->b & EVF_PERFECT) { snd_fx(4, 52300, 300, 600, 40, 0, -161, 560, 250, 40, PR_TOP); break; }
            if (e->b & (EVF_TSPIN | EVF_SPIN)) { snd_fx(1, 105000 + lines * 15000, 80, 300, 30, 6000, -120, 620, 300, 32, PR_BIG); break; }
            if (lines <= 0) break;
            int base = lines >= 4 ? 52300 : lines == 3 ? 44000 : lines == 2 ? 39200 : 32963;
            for (int c = 0; c < combo && c < 12; c++) base = base * 106 / 100;     /* combos climb a semitone each */
            if (e->b & EVF_B2B) snd_fx(7, base, 120, 360, 50, 0, -159, 650, 0, 38, PR_BIG);
            else if (lines >= 4) snd_fx(4, base, 160, 420, 50, 0, -159, 600, 125, 38, PR_BIG);
            else snd_fx(3, base, 60 + lines * 20, 200, 30, 2000 * lines, -120, 700, 300, 28 + lines * 2, PR_CLEAR);
            break;
        }
        case EV_LEVELUP: snd_fx(3, 52300, 80, 300, 30, 0, -161, 720, 250, 32, PR_BIG); break;
        case EV_GARBAGE_IN: snd_fx(50, 12000, 60, 200, 40, 2000, 0, 0, 0, 30, PR_EVENT); break;
        case EV_ATTACK: snd_fx(7, 30000 + e->a * 6000, 40, 160, 30, 12000, 0, 0, 0, 28, PR_EVENT); break;
        case EV_GEM:
        {
            if (e->a == CELL_GEM_BOMB) snd_fx(50, 6000, 80, 500, 80, -500, 0, 0, 0, 42, PR_BIG);
            else if (e->a == CELL_GEM_LASER) snd_fx(7, 200000, 60, 300, 20, -150000, 0, 0, 0, 30, PR_BIG);
            else if (e->a == CELL_GEM_SLOW) snd_fx(0, 60000, 100, 500, 0, -30000, 0, 0, 0, 34, PR_BIG);
            else snd_fx(4, 105000, 60, 400, 30, 0, -161, 500, 200, 32, PR_BIG);
            break;
        }
        case EV_OVERDRIVE_ON: snd_fx(7, 15000, 300, 500, 30, 40000, 0, 0, 0, 40, PR_TOP); break;
        case EV_OVERDRIVE_OFF: snd_fx(7, 90000, 200, 300, 0, -40000, 0, 0, 0, 30, PR_BIG); break;
        case EV_MISSION_DONE: snd_fx(4, 66000, 150, 400, 40, 0, -161, 520, 250, 38, PR_TOP); break;
        case EV_MISSION_NEW: snd_fx(5, 88000, 40, 120, 0, 0, 0, 0, 0, 22, PR_EVENT); break;
        case EV_COUNTDOWN:
            if (e->a > 0) snd_fx(3, 88000, 80, 120, 20, 0, 0, 0, 500, 30, PR_TOP);
            else snd_fx(3, 176000, 180, 300, 40, 0, 0, 0, 500, 36, PR_TOP);
            break;
        case EV_TOPOUT: snd_fx(7, 44000, 500, 900, 20, -30000, 0, 0, 0, 40, PR_TOP + 1); break;
        case EV_WIN: snd_fx(4, 52300, 500, 900, 40, 0, -161, 460, 250, 42, PR_TOP + 1); break;
        case EV_DANGER: snd_fx(3, 30000, 120, 120, 0, 0, 0, 0, 500, 22, PR_EVENT); break;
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
    for (int i = 0; i < event_count; i++) snd_event(&events[i]);
    snd_music_frame();
    snd_played = 0;
}
