# PHOSPHOR: the Continuum 93 tracker

PHOSPHOR is a music tracker that runs inside the machine: a guest C program compiled by the built-in C
compiler, like PRISMFALL. It has 8 channels, 32 XSound instruments, patterns of 1-128 rows, a 256-slot
order list, block editing with undo, meters and scopes, six colour themes, and a small player library
(`phplay.c`) that games include to play the songs it makes.

- Open `programs/phosphor/phosphor.c` from Halcyon's file browser.
- Songs: `programs/phosphor/songs/*.phs`. Demos: `neon_tide.phs` (a song), `sfx_bank.phs` (sound effects
  as instruments, for games), and eight sample songs (see "Sample songs" below).
- Options (theme, octave, last song...): `programs/phosphor/phosphor.dat`, written on save and on quit.
- `player_example.c` in the same folder is a complete, minimal game-side player (music + effects).

Sound reference: `docs/SOUND.md` (the PLAY definition and the synth). This document only describes what
PHOSPHOR does on top of it.

## How a note becomes sound

PLAY renders a whole sound from one definition and plays it; nothing about it can change afterwards and
there is no note-off. PHOSPHOR therefore decides everything about a note when it starts:

- **GATE instruments** (melodic): the note holds until the next note, `===` or `^^^` on its channel, then
  its decay plays as a release tail. The player finds that next event by reading ahead through the song as
  it will play (speed/tempo changes, breaks, jumps, the loop), so the length is exact. A GATE note never
  holds longer than the instrument's MAX LEN.
- **ONESHOT instruments** (drums, effects): always play their own attack/sustain/decay.
- Effects that change a note while it sounds are made of several PLAYs ("segments"): arpeggio (one PLAY per
  tick), ratchet (one per hit), glide (the slide, then the held pitch).
- **Stopping** (F8) stops new notes; notes already started ring out (up to MAX LEN plus their decay).
- The machine is **mono**: there is no panning.

Timing: a tick lasts `2500 / BPM` ms (125 BPM: 20 ms); a row lasts SPEED ticks. The player schedules ticks
on the millisecond clock and starts every due note when `ph_update()` runs. PHOSPHOR (and
`player_example.c`) also call it while waiting for the next frame, so notes start within about 1 ms of
their tick; a program that calls it once per frame starts them up to one frame (17 ms) late. After that the
APU adds its device buffer (10-21 ms, the same for every note). Notes of one tick are PLAYed together and
start sample-aligned. If the program stalls, the player catches up at most 8 ticks, then skips ahead.

Loudness: a note's PLAY volume is `ln(1 + A / 2)` with `A = instrument volume x note volume x channel
volume x master x song MIX / 64^5`, so with the synth's gain (`2 x wave peak x (e^volume - 1)`) a +-1 wave
peaks at exactly `A`. SQUARE and PULSE peak at half that. Several channels add up and the mix clips at full
scale: MIX is the headroom control (the shipped songs use 0B-10 for about -17.5 dB RMS, peaks below 0.95).

## Screens

The top bar shows the screen tabs (clickable), transport state (`SONG 03/1F` = order/row), play time, and
the frame work time (`CPU avg MAX worst`, ms). The status bar shows key hints or the last message, `REC`
while recording, and the file name (`*` = changed).

| Key | Screen |
|-----|--------|
| F2 | Pattern editor |
| F3 | Instrument editor |
| F4 | Song settings, order list, options |
| F9 | Disk (songs folder) |
| F10 | Help (every key) |
| F12 | Title / about (plays the song) |

F1 and F11 are taken by the host (service mode, fullscreen).

### Transport (every screen)

| Key | Action |
|-----|--------|
| F5 | Play the song from the current order slot |
| F6 | Loop the pattern being edited |
| F7 | Play the song from the cursor row |
| F8 | Stop |
| SPACE | Stop when playing; otherwise: pattern screen toggles record mode, instrument screen previews |
| CTRL+S | Save (to the current file; a new song goes to the disk screen) |
| CTRL+O | Disk screen |
| CTRL+N | New song (asks) |
| CTRL+Q | Quit (asks) |

### Pattern editor (F2)

Top: the deck (ORDER list around the current slot, INSTRUMENT list, EDIT state, OUTPUT scope with a pitch
spectrum). Then one header per channel (number, meter with peak hold, scope; click: mute, right click:
solo). Then the pattern: row numbers in hex, beat rows and bar rows highlighted, the edit row in the middle
(red while recording), the play row flashing on every row.

Each cell: `C-4 01 40 J47` = note, instrument (hex), volume 00-40 (hex), effect letter + parameter (hex).
`...`/`..` are empty fields. `===` note off, `^^^` note cut. A muted channel is drawn dim.

Moving:

| Key | Action |
|-----|--------|
| Arrows | Move (left/right step through note, instrument x2, volume x2, effect, parameter x2) |
| TAB / SHIFT+TAB | Next / previous channel |
| PGUP / PGDN | 16 rows |
| HOME / END | First / last row |
| CTRL+PGUP / PGDN | Previous / next order slot (edits that slot's pattern) |
| ALT+PGUP / PGDN | Previous / next pattern number, outside the order list (deck shows it in amber) |
| CTRL+UP / DOWN | Octave |
| CTRL+LEFT / RIGHT | Instrument |
| CTRL+0..9 | Edit step (rows the cursor moves after an entry; 0 = stays) |
| CTRL+F | Follow playback on/off |
| Mouse | Click a cell to put the cursor there; click deck entries to select them |

Entering (SPACE turns record mode on; without it the piano only plays):

| Key | Action |
|-----|--------|
| Z S X D C V G B H N J M , L . ; / | Piano, octave O (C to E of O+1) |
| Q 2 W 3 E R 5 T 6 Y 7 U I 9 O 0 P [ = ] | Piano, octave O+1 (C to G of O+2) |
| 1 | `^^^` note cut |
| ` (backquote) | `===` note off |
| 0-9 A-F | Hex digit in the instrument, volume and parameter columns (first digit, then second) |
| A-Z | Effect letter in the effect column (only the letters listed below) |
| DEL | Clear the field (note column: note, instrument and volume); SHIFT+DEL the whole cell |
| INS / BACKSPACE | Insert / delete a row in this channel (SHIFT: all channels) |
| ENTER | Play the row under the cursor (all channels) |
| ALT+1..8 / ALT+S / ALT+0 | Mute channel / solo the cursor channel / unmute all |

The keyboard layout setting (F4, KEYBOARD) swaps Y and Z for QWERTZ keyboards. Recording while the song
plays with FOLLOW on writes at the playing row.

Blocks and undo:

| Key | Action |
|-----|--------|
| SHIFT+move | Select a block (whole cells, any channels and rows) |
| CTRL+L | Select the channel; again: the whole pattern |
| CTRL+C / X / V | Copy / cut / paste at the cursor |
| CTRL+M | Mix paste: only fills empty fields |
| DEL | Clear the block |
| ALT+Q / ALT+A | Transpose the block (or the cursor cell) a semitone up / down; with SHIFT an octave |
| CTRL+I | Interpolate: volumes between the block's first and last row, and parameters when the first and last row have the same effect |
| CTRL+B | Set the current instrument on every note of the block |
| CTRL+Z / CTRL+Y | Undo / redo (48 steps; each step restores one pattern) |
| ESC | Drop the selection |

### Instrument editor (F3)

Left: the 32 instruments. Right: every field with its value and a slider (signed fields grow from the
middle); below, the generators and pictures of the envelope and the wave.

| Key | Action |
|-----|--------|
| UP / DOWN, TAB | Choose a field (TAB jumps between the columns) |
| LEFT / RIGHT | Change it (SHIFT x10, CTRL fine) |
| PGUP / PGDN, CTRL+LEFT / RIGHT | Instrument |
| ENTER | Type the name (on NAME) / preview |
| Piano keys | Preview notes (octave: CTRL+UP / DOWN) |
| CTRL+G / CTRL+SHIFT+G | Next / previous generator: makes a new random variant each time |
| CTRL+R / CTRL+M | Randomize / mutate |
| CTRL+C / CTRL+V | Copy / paste the instrument |
| Mouse | Click a field, click or drag its slider, click a generator |

With AUTO PREVIEW on (F4) every change plays the sound (at most every 8 frames).

Generators: sfxr-style PICKUP, LASER, BLAST, POWERUP, HIT, JUMP, BLIP; musical BASS, LEAD, PAD, PLUCK,
BELL, KICK, SNARE, HAT, TOM; RANDOM; MUTATE (small changes to the current sound). They keep the slot but
set the name.

Fields (stored as integers; the XSound value is in brackets):

| Field | Range | Meaning |
|-------|-------|---------|
| NAME | 15 chars | |
| WAVE | 0-21, 50-52 | XSound wave type (SOUND.md); NOISE is pitched |
| VOLUME | 0-64 | default note volume |
| MODE | GATE / ONESHOT | see "How a note becomes sound" |
| ATTACK | 0-5000 ms | |
| SUSTAIN | 0-5000 ms | ONESHOT only; a GATE note holds until its next event |
| DECAY | 0-5000 ms | the release |
| PUNCH | 0-1000 (/1000) | |
| MAX LEN | 10-9990 ms | longest GATE hold |
| TRANSPOSE | -48..48 semitones | |
| FINE TUNE | -100..100 cents | |
| BIT DEPTH | 1-16 | |
| RATE HZ | 8000-48000 | synthesis sample rate |
| DUTY, DUTY SWEEP | 0..1000, -1000..1000 (/1000) | |
| REPEAT | 0-1000 (/1000) | |
| SLIDE | -9990..9990 | pitch ramp in 1/10 % of the note per second (ramp = note Hz x SLIDE / 1000 / rate per sample) |
| SLIDE ACC | -9990..9990 | ramp of the ramp, 1/10 % of the note per second^2 (delta ramp = note Hz x value / 1000 / rate^2) |
| PITCH CUT | 0-1000 | frequency limit = note Hz x value / 1000: the sound **ends** when the pitch falls below it (0 off) |
| VIB DEPTH, VIB SPEED | 0-1000 (/1000) | |
| ARP MOD | -1000..1000 (/1000) | one jump, + up |
| ARP SPEED | 0-1000 (/1000) | |
| LOW-PASS, LP SWEEP, LP RESO | (/1000) | LOW-PASS 1000 = off |
| HIGH-PASS, HP SWEEP | (/1000) | |
| FLANGER, FLANGE SWP | (/1000) | XSound flanger offset / sweep |
| PHASER, PHASE SWP | (/1000) | XSound phaser offset / sweep |

### Song screen (F4)

Left: song fields and options (UP/DOWN choose, LEFT/RIGHT change with SHIFT x10/x16, ENTER types TITLE and
AUTHOR). Right: the order list, 16 slots per line (the restart slot in orange, the playing slot lit).
TAB switches between them; ESC goes back to the pattern.

| Field | Meaning |
|-------|---------|
| SPEED | ticks per row at the start (1-31) |
| TEMPO BPM | 32-255 |
| MIX LEVEL | 00-40 (hex): headroom, see Loudness |
| RESTART AT | order slot the song loops to |
| BEAT ROWS / BAR ROWS | highlight spacing (editor only) |
| SONG LENGTH | order slots |
| PATTERN / PATTERN ROWS | pattern at the selected slot and its length (1-128) |
| THEME | SPECTRAL, P1 GREEN, P3 AMBER, ICE, VAPOR, PAPER |
| JAM LENGTH | length of previews and jammed notes (ms) |
| AUTO PREVIEW, CH SCOPES, FOLLOW PLAY, KEYBOARD | |

Order list keys: arrows move (the `++` slot after the end appends), 0-F type a pattern number (two digits),
`+`/`-` change it, INS duplicates the slot, DEL removes it, CTRL+D clones the slot's pattern into the first
free pattern number, ENTER edits it.

### Disk screen (F9)

Lists `songs/`, with a preview of the selected file's header. ENTER loads (asks if the song changed), S
saves over the current file, A saves under a new name (type it; the first key replaces the old name; `.PHS`
is added; asks before overwriting), N new song, R refreshes. Buttons do the same with the mouse. The guest
cannot create folders: `songs/` ships with the program.

## Effects

One effect per cell; `XX` is the hex parameter. Effects on a row without a note only do anything for the
letters marked "any row". Everything here is realised when the note starts (or by retriggering): there is
no live parameter change in the synth.

| Effect | Meaning |
|--------|---------|
| `Axx` | (any row) speed: xx ticks per row, 01-1F, from this row on |
| `Bxx` | (any row) after this row, jump to order slot xx (ignored when looping a pattern) |
| `Cxx` | (any row) after this row, go to the next slot, row xx (ignored when looping a pattern) |
| `Dxx` | delay the note by xx ticks (less than the speed) |
| `Exx` | slide down xx semitones, linearly in Hz, over the note's length (gate) |
| `Fxx` | slide up xx semitones over the note's length |
| `Gxx` | glide from the channel's previous pitch to this note in xx ticks (00: one row); then the note holds at its pitch (a second PLAY with no attack) |
| `Hxy` | vibrato for this note: speed x (0-F -> XSound speed 0..0.5), depth y (0-F -> 0..0.1) |
| `Jxy` | arpeggio: the note, +x, +y semitones, one tick each, repeating for the whole note (one PLAY per tick) |
| `Kxx` | cut: the gate closes after xx ticks, with a 3 ms release |
| `Lxx` | length: the gate is exactly xx ticks, even past the next note (notes may overlap) |
| `Mxx` | (any row) channel volume 00-40 for following notes |
| `Nxx` | detune this note by xx-80 cents (80 = none, 90 = +16 cents) |
| `Qxy` | ratchet: retrigger every y ticks during this row, each hit x*8/256 quieter; the last hit holds to the end of the note |
| `Rxx` | release (decay) of this note: xx ticks |
| `Txx` | (any row) tempo: xx BPM, 20-FF |
| `Wxx` | duty cycle xx/FF for this note |
| `Xxx` | wave type xx for this note (an invalid type is ignored) |
| `Yxx` | high-pass cutoff xx/FF for this note |
| `Zxx` | low-pass cutoff xx/FF for this note (FF = off) |

Volume column: 00-40 sets the note volume (and the channel's volume for later notes without one); empty
uses the instrument's VOLUME when the cell names an instrument, else the channel's last volume. An
instrument number without a note selects it and resets the volume, nothing sounds.

Not available (the synth cannot do them): panning, volume slides and tremolo during a note, sample offset,
changing a sounding note's pitch except by the slides/glide/arpeggio above.

## Song file format (.phs), version 1

Big-endian, byte by byte. Writers: `ph_save` (phplay.c); the demos were written by an independent Python
writer of this description.

Header, 80 bytes:

| Offset | Size | Field |
|--------|------|-------|
| 0 | 4 | magic `PHOS` |
| 4 | 1 | version: 1 |
| 5 | 1 | channels: 8 |
| 6 | 1 | speed 1-31 |
| 7 | 1 | tempo BPM 32-255 |
| 8 | 1 | mix 0-64 |
| 9 | 1 | restart order slot |
| 10 | 1 | beat rows (0 = 4) |
| 11 | 1 | bar rows (0 = 16) |
| 12 | 2 | order count OC (1-256) |
| 14 | 1 | pattern record count NP |
| 15 | 1 | instrument record count NI |
| 16 | 32 | title, ASCII, NUL padded |
| 48 | 32 | author, ASCII, NUL padded |

Then:

1. **Orders**: OC bytes, each a pattern number 0-127.
2. **NI instrument records**: number (1 byte, 1-32), name (16 bytes, NUL padded, 15 used), field count F
   (1 byte), then F signed 32-bit fields in this order (fields past F keep their defaults; fields past the
   reader's own count are skipped, so later versions may append fields):

   | # | Field | Default | | # | Field | Default |
   |---|-------|---------|-|---|-------|---------|
   | 0 | WAVE | 3 | | 16 | DUTY | 0 |
   | 1 | VOLUME | 48 | | 17 | DUTY_RAMP | 0 |
   | 2 | MODE (0 gate, 1 oneshot) | 0 | | 18 | REPEAT | 0 |
   | 3 | ATTACK ms | 2 | | 19 | FLANGER | 0 |
   | 4 | SUSTAIN ms | 200 | | 20 | FLANGER_RAMP | 0 |
   | 5 | DECAY ms | 60 | | 21 | PHASER | 0 |
   | 6 | PUNCH | 0 | | 22 | PHASER_SWEEP | 0 |
   | 7 | TRANSPOSE | 0 | | 23 | LPF | 1000 |
   | 8 | FINETUNE | 0 | | 24 | LPF_RAMP | 0 |
   | 9 | SLIDE | 0 | | 25 | LPF_RES | 0 |
   | 10 | DSLIDE | 0 | | 26 | HPF | 0 |
   | 11 | LIMIT (pitch cut) | 0 | | 27 | HPF_RAMP | 0 |
   | 12 | VIB_DEPTH | 0 | | 28 | BITS | 16 |
   | 13 | VIB_SPEED | 0 | | 29 | RATE Hz | 44100 |
   | 14 | ARP_MOD | 0 | | 30 | MAXLEN ms | 2000 |
   | 15 | ARP_SPEED | 0 | | | | |

   Units as in the instrument table above. Instruments not stored are the default (a 50% square GATE
   instrument, no name). The saver stores an instrument when it has a name, differs from the default or is
   used.
3. **NP pattern records**: number (1 byte, 0-127), rows R (1 byte, 1-128), then R x 8 cells, row by row,
   channel 0 first. Each cell is a mask byte followed by the fields it names:

   | Mask bit | Bytes | Field |
   |----------|-------|-------|
   | 0 (1) | 1 | note: 1-96 = C-0..B-7 (C-4 = 49, A-4 = 58 = 440 Hz), 97 `===` off, 98 `^^^` cut |
   | 1 (2) | 1 | instrument 1-32 |
   | 2 (4) | 1 | volume 0-64 |
   | 3 (8) | 2 | effect letter (ASCII, `A`..`Z`, 0 = none), parameter |

   An empty cell is one 0 byte. Patterns not stored are empty and 64 rows long. The saver stores a pattern
   when it is used by the orders, holds anything, or is not 64 rows long.

The file ends after the last pattern record. A reader must reject a file whose magic, version (> its own),
channel count, or any record bounds are wrong; `ph_load` checks the whole file before changing the song.

## Player library (phplay.h / phplay.c)

One include gives a game everything (the header comes with it):

```c
#include "../phosphor/phplay.c"     /* from programs/<yourgame>/ */

static PhSong music, sfx;

int main(void)
{
    ph_init();
    ph_load(&sfx, "programs/phosphor/songs/sfx_bank.phs");
    if (ph_load(&music, "programs/phosphor/songs/neon_tide.phs")) ph_play(&music, 0);
    for (;;)
    {
        /* ... game frame; a sound effect: */
        if (coin_taken) ph_note(&sfx, 1, 48, 64, 0, 7);    /* instrument 1, C-4, full volume, channel 7 meters */
        ph_update();
        /* ... draw, present; while waiting for the next frame: */
        while (waiting) ph_update();                      /* optional: ms-exact ticks */
    }
}
```

| Function | |
|----------|-|
| `void ph_init(void)` | once, before anything else |
| `int ph_load(PhSong *s, const char *path)` | 1 = loaded. 0 = missing, too big or invalid (the song is not changed) |
| `int ph_save(PhSong *s, const char *path)` | writes the file, returns its size (the folder must exist) |
| `void ph_song_init(PhSong *s)` | an empty song |
| `void ph_play(PhSong *s, int order)` | play from an order slot (loops to the restart slot) |
| `void ph_play_from(PhSong *s, int order, int row)` | play from a row |
| `void ph_play_pattern(PhSong *s, int pattern, int row)` | loop one pattern (B and C ignored) |
| `void ph_stop(void)` | no new notes; started ones ring out |
| `void ph_update(void)` | starts what is due; call every frame (cheap when nothing is due) |
| `void ph_mute(int ch, int on)` | mute a channel 0-7 |
| `void ph_note(PhSong *s, int inst, int note, int vol, int len_ms, int ch)` | one note outside the sequencer: instrument 1-32 of s, note 0-95 (48 = C-4), volume 0-64, GATE length in ms (ONESHOT instruments ignore it), ch = whose meters show it |
| `int ph_level(PhChan *c, unsigned int now_ms)` | 0..256 envelope level of a channel's last note (meters) |

State in the global `PhPlayer ph`: `ph.state` (`PH_STOPPED`, `PH_SONG`, `PH_PATTERN`), `ph.order`,
`ph.row`, `ph.speed`, `ph.bpm`, `ph.loops` (times the song wrapped), `ph.master` (0-64, default 64),
`ph.loop` (1 default; 0: the song stops at its end instead of wrapping), `ph.ch[0..7]` (`PhChan`: last
note, instrument, volume, `mute`, and the `v_*` fields of the last PLAY: start ms, attack/hold/release ms,
amplitude, wave, Hz).

One song plays at a time (one global player); any number of songs can be loaded and used as instrument
banks for `ph_note`. A `ph_note` while music plays is an extra voice on top: it does not interrupt the
music's channel.

Cost: the guest CPU pays only when notes start: about 2-4 thousand instructions per note (measured on a
desktop: 22 us per `ph_note`, 38 us per sequenced note with the look-ahead), so a row of 8 notes costs
about 0.3 ms; between ticks `ph_update` is a
clock read. Memory: each `PhSong` allocates 640 KB of cells on first use (128 patterns x 128 rows x 8 x 5)
and the library one 800 KB file buffer; the guest's `malloc` never frees, so reuse `PhSong` variables
instead of loading into new ones. The synthesis itself runs on the host's audio thread.

## Sample songs

Original songs in `songs/` that show the machine and the tracker; all by "Continuum 93", all 8 channels.
Each was played once through the player library and rendered with the XSound synth: MIX is set so they sit
at about the same loudness (-17 to -18.5 dB RMS, peaks below 0.95 of full scale) with at most 19 sounds
at once. They loop to order slot 01 (after the intro), except the jingle pack.

| File | Title | Style | Key, tempo | Length | Shows |
|------|-------|-------|------------|--------|-------|
| `pixel_sunrise.phs` | PIXEL SUNRISE | chiptune title theme | D major, 150 | 1:10 | square lead + pulse harmony in thirds, `J` chord arps, triangle bass, `G` glides, `H` vibrato, `Q` hat and snare rolls, tom fills |
| `vector_bloom.phs` | VECTOR BLOOM | demoscene driver | C minor, 138 (144 last lap) | 1:27 | fast `J` arps, an echo channel (the lead 3 rows later, darker), resonant saw bass with a filter sweep, `D` ghost claps, noise riser, `C` break after half a pattern, `A0C` half-speed break, `Z` pad opening, `T` tempo up |
| `aurora_drift.phs` | AURORA DRIFT | slow ambient | D dorian, 66 (56 at the end) | 2:00 | long-attack pads (MAX LEN 9 s), `N` detuned voice pairs, `Z` filter per section, ring-mod bells with an echo, vibrato/flanger lead with `G` glides, pink-noise wind, `T` ritardando |
| `rubber_circuit.phs` | RUBBER CIRCUIT | funk groove | E dorian, 104 | 1:42 | filter-pluck bass with `G` slides, `K` cut ghost notes and `E`/`F` drops, swung 16ths (`D02` on every odd row), auto-wah clav (`Z` changes on every stab), tine piano guide tones, brass stabs |
| `banners_vale.phs` | BANNERS OF THE VALE | heroic RPG overworld march | F major, 120 | 1:20 | brass lead with French horn thirds, string ostinato, timpani, march snare with `Q` rolls, a quieter bridge with `M` channel-volume swells |
| `rust_furnace.phs` | RUST FURNACE | dark industrial techno | F phrygian, 128 -> 132 | 1:21 | per-instrument BIT DEPTH (5-8) and RATE HZ (8-22 kHz), ring-mod metal, a REPEAT piston, a PITCH CUT zap, 3-against-4 stabs with `W` duty per note, `X` wave per note, `Y` high-pass per note, `L` / `R` lengths, phaser drone |
| `jingle_pack.phs` | JINGLE PACK | eight game cues | various, 80-160 | 0:50 | LEVEL CLEAR, GAME OVER, POWER UP, HIGH SCORE, SECRET FOUND, LIFE LOST, BOSS WARNING, CONTINUE; `T` per cue, `B` stops |
| `last_lantern.phs` | THE LAST LANTERN | ballad in 3/4 | G major, 84 (rit. to 56) | 1:45 | BAR ROWS 12, a gliding (`G`) and bending (`E`/`F`) phase-distortion lead, dynamics from the volume column and `M`, waltz piano, strings, cello bridge, `T` ritardando |

The jingle pack plays all eight cues in a row from slot 00 and then stops in silence (slot 10, a one-row
pattern whose `B` jumps to itself). For a game, each cue also has its own slot followed by such a stop:
`ph_play(&jingles, 17 + 2 * k)` plays cue k once (k: 0 LEVEL CLEAR, 1 GAME OVER, 2 POWER UP, 3 HIGH SCORE,
4 SECRET FOUND, 5 LIFE LOST, 6 BOSS WARNING, 7 CONTINUE). Every cue ends with `===` on all channels, so
nothing holds into the next slot.

## Limits and known issues

- 8 channels, 32 instruments, 128 patterns of up to 128 rows, 256 order slots.
- No note-off after the fact: stopping or jumping elsewhere lets sounding notes ring out.
- Meters and scopes are drawn from what was PLAYed (envelope, wave and pitch), not from the audio output.
- `B`/`C` loops in a song are followed by the GATE look-ahead too, up to 256 rows or MAX LEN.
- Play time on the top bar is approximate after tempo changes.
- The keyboard layout comes from the host's key codes: QWERTY and QWERTZ (Y/Z swap) are handled.
