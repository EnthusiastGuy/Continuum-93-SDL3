# Decisions and open questions

Status: **DECIDED** (with date) or **OPEN** (waiting on the user). Never reopen a decided
item without new information; add a new entry instead.

## D-1 Language and stack — DECIDED 2026-11-03
C++20, SDL 3.4.x statically linked, static C runtime on Windows, one executable plus `Data/`.
Multiplatform from day one (user, 2026-11-03).

## D-2 Service mode / debugger — DECIDED 2026-11-04 (user): faithful recreation
Recreate the reference's service UI pixel for pixel, or rebuild it with Dear ImGui
(faster to write, looks modern, adds ~1 MB)? Proposal: Dear ImGui, last phase.

## D-3 ContinuumTools remote debugger and the debug server — DECIDED 2026-11-04 (user): dropped for now
The reference starts a TCP debug server at boot for ContinuumTools. Port it, drop it, or
port it bound to localhost only? Proposal: drop until asked; if ported, localhost only.

## D-4 Log location — DECIDED 2026-11-03 (revisit if the user objects)
Per-user data folder (`%LOCALAPPDATA%\Continuum 93\logs`), rotating, like
Last-Known-Reality. The reference wrote next to the exe. Alternative: a "portable"
mode writing beside the exe when a `portable` file exists there.

## D-5 SDL source — DECIDED 2026-11-03 (revisit if the user objects)
FetchContent pinned to `release-3.4.20` (downloaded once at configure). Alternative:
vendor as a git submodule for offline builds.

## D-6 Opus audio — DECIDED 2026-11-04 (accepted for now)
The reference's `.ogg` files are Opus. libopus 1.5.2 + libogg 1.3.6, static via FetchContent, library
only (no programs/tests/docs), app target only: +195 KB on the Windows exe (whole audio port included).
Converting the sounds to WAV/QOA instead would break guest programs that load their own `.ogg`.

## D-7 Reference quirks — DECIDED 2026-11-03
Port quirks faithfully; list each here so they can be fixed deliberately later.
- `VCL` is wired to the `VDL` handler (`InstructionSet.cs`): VCL *updates* layers
  instead of clearing them. Kept.
- Visibility bits index back buffers (top first) while auto/manual bits index pages.
  Kept.
- Out-of-range RAM (> 16 MB + 3), register indices 26–31 for 16+ bit views, more than
  8 video pages: the reference threw and halted. The port wraps or clamps (no UB).
  Programs that relied on the crash are not a concern.

## D-8 Reference bug: unchecked memory fill — FOUND 2026-11-03, needs the user's call
`Memory.SetBytesToRAM` / `SetBytesToRAMRepeated` (used by the `LD (dest),value,n[,repeat]`
fill variants, 110+ of them) write through an unsafe pointer without bounds checks. A count
or address that runs past 16 MB writes outside the RAM array: the oracle crashed the .NET
process with an AccessViolation. The port will clamp/wrap at 24 bits like every other
access. Worth fixing in the C# project too.

## D-9 Unknown operand shapes are an assembler error — DECIDED 2026-11-04 (user)
The reference assembler, for a line whose operand shape has no opcode-table entry (e.g. `LD (rrr), n`)
or whose mnemonic is unknown (`//INT ...`: `//` is not a comment; stray `DR`/`ER`), emits only the primary
opcode byte (0x00 for an unknown mnemonic) with no error; the byte then swallows the start of the next
instruction. The port makes such a line an error, counted like the reference's "unrecognized operand"
errors (one per line), and emits nothing for it:
`Assembler: <path> line N: 'LD (BCD), 0': no LD form takes operands (rrr),nnn` / `...: unknown mnemonic //INT`.
Shipped sources fixed: font-test (`//INT`, `//WAIT` -> `;`), isometric-demo and oldOS os/os v2
(`LD (x), 0` -> `LD (x), 0, 1`; `DR`/`ER` commented out); they assemble byte-identical to the reference.
conformance --asm/--basic count such cases as "expected divergence (D-9)" (all but the bytes must still
match). The reference BASIC compiler's generated code also hit it (`CP A, HI`, `INT ABCD`, ...); fixed
with D-18.

## D-10 CP sets comparison flags, not carry/zero — NOTE
Programs branch after CP with `EQ/NE/LT/GT/LTE/GTE`; `C`/`NZ` after CP test stale flags.
Not a bug, a convention worth remembering when writing test programs.

## D-11 Keyboard: SDL keycodes, not scancodes — DECIDED 2026-11-04
The reference (MonoGame DesktopGL on SDL2) maps SDL *keycodes* to `Keys` (Windows VK numbers),
so layouts behave as there (AZERTY's physical Q gives `Keys.A`). The port does the same. SDL3
differences: no `MAIL` key; `MEDIA_PLAY` and `MEDIA_PLAY_PAUSE` both map to MediaPlayPause.

## D-12 Input callback timing — DECIDED 2026-11-04
The reference rewrote IP from the UI thread with no synchronisation. The port raises a pending
flag and the CPU pushes IP and jumps at the next instruction boundary (same observable effect,
no race). Phase 9 folded `running` into the same word (kStopBit, D-29): one check per instruction.

## D-13 Guest paths cannot leave the file system root — DECIDED 2026-11-04
The reference passed `..`, `C:\...` and `\...` straight to the host, giving guest programs the
whole disk. The port treats such paths as missing and refuses saves (logged). Security at a
trust boundary; no legitimate program needs it.

## D-14 LoadPalette (INT 4, 0x32) — reference bug, port does the intent — DECIDED 2026-11-04
The reference wrote a null pixel buffer, crashing its game thread and never resuming the CPU.
The port writes the palette at the destination and the colour count to the register.

## D-15 Number formatting is fixed en-US — DECIDED 2026-11-04
INT 5 used .NET `ToString(format)` in the current culture; the reference's tests and machines are
en-US (`12.45%`, `$`, `∞`). The port implements .NET's standard + custom numeric formats in en-US
on every host (425,880 cases checked against real .NET 8, 0 mismatches).

## D-16 Where the reference threw, the port halts — DECIDED 2026-11-04
An exception escaping the C# CPU loop stopped the machine; the port stops it too (and logs the
reason) for file-system errors, invalid formats, chars > 255 in the key buffer, etc. Cases are
kept in `tests/throw/` (the oracle confirms each one throws).

## D-17 "CPU MHz" is a real-hardware-equivalent clock — DECIDED 2026-11-04 (user: "as close to actual hardware MHz as possible")
The reference's cycle counts (`Tools/InstructionCycleBenchmark`) were calibrated on the C# emulator
itself (fastest instruction = 2 ticks), so its "MHz" was self-referential (the port showed ~3800).
The MHz is computed only by the guest's CPU benchmark (cycles per loop x runs / time); no emulator
code involves cycles. The benchmark now counts the cycles real hardware would take: an in-order,
single-issue pipelined CPU with on-chip cache, the i486 class (1993, the machine's era): register
ALU/move 1 cycle, taken branch 3 (not taken 1), +1 per memory access. Its LD/DEC/CP/JR loop is
6 cycles (was 28). The figure is the clock such a chip would need to keep up with the emulator.
It also times with the 100 ns clock (INT 0 0x03 mode 1) over 16 M runs instead of 1 ms over 10 M
(the loop now ends in ~0.12 s), and reloads DrawText's registers per line (DrawText returns its box
in them, so the designation and messages used to draw off-screen). Result here: ~800 MHz ("Odin I"),
3 runs within 1%. Not done: a throttled fixed-clock mode (possible later on the same cycle model).

## D-18 Reference BASIC string runtime crashes — FIXED 2026-11-04 (user: "yes, fix it")
The reference emitter's string helpers (UCASE, LCASE, TRIM, STRING, INSTR, `+`, and also LEN, ASC,
LEFT, RIGHT, MID, CHR, VAL, LTRIM, RTRIM) and much of its other output faulted. Causes: 32-bit temps
used where 8/16/24-bit operands are needed (they assembled to a lone opcode byte, D-9), helpers
overwriting their own inputs, and results lost at `POP A, U`. The port emits fixed code by default;
`compileBasic(..., reference = true)` keeps the reference's text byte for byte (all fixes sit in `!ref_`
branches of `src/basic.cpp`). New runtime `src/basic_helpers_d18.inc`: one register convention, inputs
through the register stack, numeric results survive the restore. A helper result holds at most 31
characters, a variable at most 15 (assignment copies 16 bytes and terminates; short literal-initialised
strings reserve 16). STR$ uses format `""` (`"{0}"` printed its braces). Every line the corpus could not
encode is fixed (operand widths, int/float conversions, MOD/`\`/NEG/WAIT r, `LD .label, r`, float hex
without 0x, GOTO/GOSUB targets, `#DB` control characters): the 341-program corpus assembles with 0 errors.
Tests: `conformance --basic` compares reference mode with the oracle and requires the fixed output to keep
errors/log and assemble cleanly ("expected divergence (D-18)"); `conformance --basicrun tests/basicrun`
runs 7 programs that check results (all fail in reference mode).
Not changed (valid code, wrong semantics; follow-ups): PRINT of a non-literal string expression prints an
integer; string compares compare addresses; INPUT into an integer stores the char in the high byte;
MOUSE/TIME/TICKS clobber live temps in A..J; DIV is unsigned; array element assignment ignores the index;
WAIT is in milliseconds (the spec says frames); `#ORG 080000` is read as decimal.

## D-19 Build interrupts read sources under Data/ — DECIDED 2026-11-04 (user confirmed): builds may read Data/
The dual-boot selector (`boot.c`) builds `../os/q.asm` and `../os/halcyon/halcyon.c`, relative to the
guest file system root; under D-13 both were refused, so it could boot neither. INT 0 0xC0/0xC2 (and
the C compiler's `#include`s during a guest build) now accept paths anywhere under `Data/` (the root's
parent), still nothing outside it; every other file interrupt (and INT 0 0xC1 BuildBasic) keeps D-13.
The boot program itself is chosen by the host (`init.cfg`), so its includes are not sandboxed.

## D-20 C compiler: where the reference threw — DECIDED 2026-11-04
The C# compiler lets some .NET exceptions escape `Compile` (int.MinValue / -1 in a constant, a token
read past the end, unsized stores). The port returns `CcResult.fatal` instead (`Loaded.fatal`, shared
with assembler throws); a guest build (INT 0 0xC2) then halts the machine (D-16), a boot program is not
loaded. `tests/cc/throw_*.c` keep the candidate cases (the oracle records which ones really throw).

## Decisions confirmed by the user on 2026-11-04
- D-2: Service mode is a faithful recreation of the reference's look and behaviour, drawn with SDL
  (no Dear ImGui).
- D-3: no debug server / ContinuumTools listener for now (no network port, no firewall prompt).
- D-19: builds (INT 0 0xC0/0xC2 and their #includes) may read anything under Data/; every other
  guest file access stays inside Data/filesystem (D-13).

## D-21 Audio: what the port reproduces and what it does not — DECIDED 2026-11-04
**XSound and PLAY superseded by D-43 (2026-11-29):** the synth is now jsfxr's algorithm, not the
reference's PCM bit for bit; each PLAY plays its own definition; the APU thread no longer dies (a sound
that cannot start is dropped and logged). What follows is the original decision; its XSound parts no
longer hold.
Reproduced (they are what a guest hears on the reference): ~~XSound PCM bit for bit; PLAY plays the
*last* PLAYed definition when several pile up before the APU thread runs (the C# lambda read a field
late); the APU thread dies, sound off until restart, where the reference's threw on it (empty sound,
sample rate outside 8000..48000, a 257th concurrent sound, a delay index made negative); a sound that
never ends (envelope float clock stalls at 2^24 samples) counts as such a death instead of hanging a core;~~
WAV streams lose their last 250-500 ms when not looped (Stop on EOF drops queued chunks); bytes after
the WAV data chunk play as audio; mono is panned centre at -3 dB (OpenAL Soft). PLAY definitions the
reference failed to parse (bad wave type, COMPLEX type listed twice) halt the machine (D-16).
Not reproduced: the reference's Ogg player decoded the OpusHead/OpusTags packets as audio, forced mono
and submitted whole 120 ms frames (it could not play a real file and no guest path reaches it); the port
decodes Ogg Opus properly. OpenAL Soft's output limiter is not emulated (SDL clips at full scale).
No guest instruction or interrupt reaches the WAV/Ogg channels in the reference; the API is kept for
when one does.

## D-22 Window resizing letterboxes — DECIDED 2026-11-04
The reference forced the window back to 16:9 (width from height) on every resize. The port lets the
window take any size and letterboxes the 480x270 canvas (SDL logical presentation); the picture is the
same and the window manager is not fought. Mouse mapping already accounts for the bars.

## D-23 Service mode keeps typed text from the guest too — DECIDED 2026-11-04 (task brief: "the guest sees no keys")
The reference stopped registering key downs while service mode was open (and cleared the held keys on F1),
but its TextInput handler still put typed characters into the guest's buffer and fired the keyboard
callback. The port blocks both; key releases still go through so nothing sticks.

## D-24 Leaving service mode with F1 resumes the machine — DECIDED 2026-11-04 (user)
The reference turned step-by-step on with F1 and never off on leaving, so the machine stayed frozen
(title ", debugging") until the user re-entered and pressed F8 or F5. The port now calls
`ops::ContinueExecution()` when F1 leaves service mode (log: "service mode off; CPU resumed at ...").
Verified live: F1 during the boot selector's countdown, F1 again, the countdown finishes and Halcyon boots.

## D-30 3D view on the CPU renderer stays approximate — DECIDED 2026-11-04 (user)
Without a GPU, ~1.9% of the 3D view's pixels differ from the GPU path (SDL's software triangle
rasterizer). The user accepted it; a custom exact rasterizer is not worth it for now.

## D-25 Service-mode quirks kept — NOTE (2026-11-04)
- Windows whose content area is smaller than the 8 px clip inset (STATUS, height 30) get a negative
  scissor; MonoGame's GL backend rejects it and keeps the full-screen scissor, so the status text draws
  past the window's bottom edge. Reproduced (`Window::DrawContentClipped`).
- Proportional text draws each glyph's ink width from the cell's left edge, not from the ink offset.
- `GetMemoryWrapped` (register memory column) wraps 0x1000000 to 1, not 0.
- DEBUG opens service mode without resizing the window or clearing held keys (only F1 does both).
- The disassembler stops where the reference threw (operands its tables cannot render, RAM end + 3).

## D-26 Memory activity tracking only while service mode is open — DECIDED 2026-11-04
The MEMORY MAP needs the reference's MemoryActivityTracker (every RAM read/write/fetch marks its 256-byte
page). The reference armed it on F1 and disarmed it on leaving, but paid an `Enabled` check in every
accessor. The port keeps the normal CPU loop and the Machine accessors exactly as they were: F1 sets
`Machine::kTrackBit` in `callbacksPending` (the one check the loop already makes), and `serveCallbacks()` (out of line,
so the loop's code is unchanged) hands the CPU to a second copy of the instruction tables (`src/service/cpu_tracked.cpp`, the same `cpu_ops.inc` built
against `TrackedMachine`, whose fetch/rd/wr also mark pages) until the bit is cleared. `conformance --bench`
is unchanged (≈426 M instr/s before, ≈428 after); the tracked loop runs at ≈368 M (86%). A branch for it inside
run()'s loop cost the WATCHER's per-instruction path 25% (237 -> 178 M), hence serveCallbacks. As in the reference, DEBUG opening service mode
does not arm it (only F1 does). Interrupt handlers are compiled once and do not mark pages (the reference's
video/string interrupts did through MEMC.Set8bitToRAM); recorded as a shortcut in cpu_tracked.cpp.
Reference quirks the MEMORY / MEMORY MAP windows keep (verified on the running reference): the map's
`0x1000000d` is the hex literal 0x1000000D (≈16x RAM), so bricks hold 16x the bytes the area has room for
and MapRows (scrollbar, Ctrl+wheel step) counts 16x the bricks; both hover popups are drawn twice
(WindowManager, then ServiceGraphics' second pass), so their backgrounds are denser, and the MEMORY popup's
second pass draws even with its window minimised; the map popup's wheel position starts at 0, so it opens
scrolled by one when the wheel was ever used; popup positions are clamped with sizes they do not have
(200x100, 280x260); the MEMORY window's own reads mark pages 0-1 (it reads through Get8bitFromRAM).

## D-27 WATCHER and IMMEDIATE: the reference's thread races — DECIDED 2026-11-04
Both windows touched the machine from the UI thread while the CPU thread polled its trap with Sleep(1).
Measured on the running reference and settled to its usual outcome, deterministically:
- F5/F8 while every WATCHER condition holds: its per-frame check re-stopped the machine before the CPU ran
  (4 of 5 presses). The port checks the conditions once more when the trap is left by a resume
  (`serveCallbacks`), so the machine does not move. Conditions are also checked after every instruction (kept).
- IMMEDIATE Ctrl+Enter while stepping: the reference's CPU thread often slipped one instruction past the
  return address (3 of 4 runs). The port parks the CPU, so it stops at the return address (the other outcome).
- IMMEDIATE Ctrl+Enter while running: the reference wrote IP mid-instruction (the jump could be lost or tear
  an instruction). The port stops the CPU at an instruction boundary, jumps, and lets it run (as D-12).
- Where the reference threw out of its UI thread and the app died (an assembler fatal, a WATCHER address past
  RAM + 3), the port shows "Compile errors: n+1" / wraps the address; an illegal instruction in the snippet
  halts the machine ("Immediate did not return within limit").
- Bits: kTrapBit 31, kTrackBit 30 (D-26), kWatchBit 29; `serveCallbacks` keeps all three (`kModeBits`), and the WATCHER's conditions are checked in the tracked loop too (it calls `serveCallbacks` whenever any other bit is set).

## D-28 Command line — NOTE (2026-11-04)
- As the reference: the first `-help`/`-docs`/`-png2font` ends processing; unknown arguments are logged and
  the machine still does not start (the reference processed arguments in its first Update, then exited).
- Port differences: no window opens (the reference's "briefly shows up"); a failed `-png2font` (missing,
  not `.png`, undecodable, unwritable) exits with 1 and an ERROR line (the reference exited 0, or crashed
  on a bad PNG); `-docs` is not ported (HTML generated from C#-only metadata) and logs a WARN.
- `-help` goes to stdout and the log. A Windows release build is GUI-subsystem, so stdout is visible only
  when redirected (`continuum -help > help.txt`); no AttachConsole (Windows-only API, not worth it here).

## D-29 CPU dispatch: ip in a register, fused table, threaded handlers — DECIDED 2026-11-04
- Handlers are `uint32_t op(Machine&, uint32_t ip)`: ip arrives past the bytes dispatch read and the handler
  returns the next instruction's address; operand fetches advance the local. `Machine::ip` is stored once per
  instruction, so other threads (service mode, the log) still see a boundary, never a mid-instruction value.
  Interrupts get `Machine::ip` set before they run and may move it (INT returns it).
- `gSub[first][second]` is the one dispatch table of `run()`/`step()`: family rows hold the sub-op handlers,
  one-byte opcodes fill their row (through `one<>`, which gives back the byte). The tracked loop keeps the
  byte-wise `gTop` path, so the MEMORY MAP marks exactly the bytes fetched, as before.
- Threaded: a handler ends in `C93_NEXT(ip)`, which jumps straight to the next handler unless
  `callbacksPending` is non-zero. Clang/GCC 15+: `musttail` guarantees the jumps. MSVC turns them into jumps
  at /O2 but without a guarantee (a few float handlers keep a call), so the chain also returns to `run()`
  once the stack is 16 KB below its frame (`_AddressOfReturnAddress`): depth bounded in every build, Debug
  included. Other compilers, and the tracked copy: plain return to the loop.
- `running` is a view of kStopBit in `callbacksPending` (same load/store/= API), so the loop and the chain
  test one word. `step()` sets kStepBit around its instruction so a chained handler stops after it.
- Cost: WATCHER-armed runs ~5% slower on MSVC (every instruction leaves the chain); faster on GCC.
- Measured in PLAN.md → Benchmarks; behaviour checked by every suite plus `--bench` (each mix's end state
  under `run()` equals `step()`'s, plain, watched and `--tracked`).

## D-31 Float SIN/COS/TAN/CBR follow the host's libm in the last bit — NOTE (2026-11-04)
- The oracle is .NET on Windows: `MathF.Sin/Cos/Tan/Cbrt` call the Windows CRT. The port calls the host's
  `std::sin/cos/tan/cbrt(float)`, so Linux (glibc) and the web (musl) differ from the vectors by 1 ULP in
  ~1/4 of the CBR cases and a few SIN/COS/TAN cases (373 of 103,487; every other instruction matches). The
  reference on .NET for Linux/macOS would differ the same way.
- Tried: computing in double and rounding once (correctly rounded everywhere). It broke 353 cases on
  Windows: the Windows CRT is not correctly rounded either, so no portable formula reproduces it.
- Upgrade path if bit-identical floats across hosts ever matter: ship our own float sin/cos/tan/cbrt
  (then Windows differs from the reference instead).

## D-32 Linux and web builds run in Docker — DECIDED 2026-11-04 (user: "easy to build them all at once")
- `build linux|web|all` (both scripts). Linux: Debian bookworm image (`docker/linux.Dockerfile`):
  glibc 2.36, so one binary runs on Raspberry Pi OS bookworm, Ubuntu 22.04+, Debian 12+; clang 16 for
  musttail (bookworm's GCC 12 has none, D-29). arm64 builds emulated (QEMU) instead of a cross toolchain.
- Web: `emscripten/emsdk:6.0.13`, pinned. pthreads (the CPU and APU keep their threads, so the page needs
  COOP/COEP headers), `-fwasm-exceptions` (the compilers throw), `-mtail-call` (musttail). The main loop
  is `frame()`, called by `emscripten_set_main_loop` on the web and by `while` elsewhere.
- macOS builds only on a Mac (Apple SDK licence); `./build.sh` there.

## D-33 A NaN made by a float op gets the x86 bits on every host — DECIDED 2026-11-04
- x86 (the reference's hardware) makes `0xFFC00000` from non-NaN operands (sqrt(-1), 0*inf, pow(-2, 0.5),
  sin(inf)); ARM makes `0x7FC00000`, WebAssembly either. Found on Linux arm64: 24 SQR/ISQR/POW variants failed,
  22–56% of their cases. The bits are guest-visible (LD of a float register to memory, compares of raw bits).
- `x86Nan(result, operands...)` (ops.h) in float MUL/DIV, POW, SQR/ISQR, SIN/COS/TAN; compiled out on x86.
  Operand NaNs are left to propagate (same on both). FADD/FSUB never store a NaN (they keep the operand).

## D-34 CRT filter: our own (MIT), on the CPU, on by default — DECIDED 2026-11-04 (user: own filter, "same look")
- The Fantastic-Dizzy port's filter is libretro's zfast_crt_curvature (GPL-2.0+); the user chose an own MIT
  filter with the same ingredients over making the binaries GPL. `src/crt.cpp`: per-axis bend (rows up to 3%
  wider toward top and bottom, columns 4% taller toward the sides; edge middles fixed, so the whole picture stays
  visible and its corners curve into black glass: the first radial barrel cut them off), rounded corners, a soft rim, gaussian scanline beam that widens on bright pixels (falloff 3.2 → 1.0,
  boost 1.3), RGB phosphor triad per output column (off-colours -22%, half on white).
- Moiré (user, 2026-11-04): below ~3 output pixels per scanline, point-sampled deep gaps beat against the grid.
  The beam is averaged over each output pixel's height, its depth eases to its mean from 3 px/line to 2, and the
  mask fades from 3 px/column to 2. Checked on Q OS's flat beige at 2.24 px/line: no bands.
- CPU only, one path for every renderer (D3D, Vulkan, Metal, GL, WebGL, software): same pixels everywhere and no
  shader toolchain. Position-only work is a per-pixel table rebuilt on resize; a frame is a 2-tap blend plus
  lookups: 4.4 ms at 1440x810, 7.8 ms at 1080p (`conformance --crt`, Ryzen 9 9950X3D). Rendered at the
  letterbox's real pixel size (crisp mask, no moiré); past 2.2 Mpx at 1/2, 1/3... and scaled by the GPU.
- `crtFilter=true|false` in init.cfg, on by default (user): the default file says true and a missing key means
  on, so existing init.cfg files get it too; `false` gives the reference's look. The service view stays unfiltered.

## D-35 Halcyon shows the processor speed — DECIDED 2026-11-04 (user: "report the CPU correctly ... in the OS")
- `hal_bench.c`: the CPU benchmark program's own loop and cycle model (D-17), 16 M runs in 32 slices of 500,000,
  one per frame before the frame's work, so the desktop stays live. Once per cold start (a warm return keeps it).
- Shown: the top bar ("815 MHz" beside "16M RAM", counting up in the accent colour while measuring); Pulse
  ("Odin I  815 MHz" under the CPU load; a click on the chart measures again); About ("Odin I processor, 815 MHz"
  in the line that was blank). Name from INT 0 0xF0, as the program.
- The C oracle was regenerated: the reference compiles the new Halcyon to the same code (cc 542/542).

## D-36 Packages and the website — DECIDED 2026-11-04 (user: zips for all platforms, macOS apart; a site to host)
- `package.cmd` / `package.sh` → `dist/continuum93-<windows-x64|linux-x64|linux-arm64|web>.zip` and `dist/web/`.
  Zipping runs in the emsdk image (it has Info-ZIP), so every host makes the same zips with Unix modes kept.
  Each zip copies the repo's `Data/`, never the build folder's (local init.cfg, service layout).
- Zip names carry no version: the site's buttons link fixed names; the version is written into the page.
- `package-macos.sh` runs on a Mac (native arch; universal binary not tried: unverifiable here).
- Site: the machine in an iframe (SDL fill-document owns its document); headers by `.htaccess`/`_headers`, with
  our own small service worker (`coi-sw.js`) as the fallback rather than the third-party coi-serviceworker.

## D-37 macOS: strtof for float literals, macOS 13.3 minimum — DECIDED 2026-11-04 (user: publish a Mac zip)
- Apple's libc++ has no float `std::from_chars`; the assembler and BASIC parse float literals with strtof instead
  (on every OS, one path). Both inputs are checked as plain decimal first, so strtof's hex/inf spellings never apply.
  Correctly rounded like from_chars; out of range gives inf/0 as .NET does. The old double-then-float fallback is gone.
- `CMAKE_OSX_DEPLOYMENT_TARGET 13.3`: the first macOS with float `std::to_chars`, which the .NET-style float
  formatting needs. Older Macs are not supported.

## D-38 Bootable PC images: our own minimal Linux, no Mesa, no udev — DECIDED 2026-11-04 (user: "boot as fast as possible and be as small as possible"; keyboard, USB storage, mouse, gamepad)
- x64 (UEFI + BIOS) and x86 (BIOS + 32-bit UEFI) stick images, `build boot`; Raspberry Pi later. docs/BOOT.md.
- No distro and no Buildroot: Linux 6.18 LTS from `tinyconfig` + `boot/kernel.config`, all built in, initramfs
  inside the kernel file (EFI stub: UEFI runs it with no bootloader; syslinux for BIOS). busybox init.
  The x64 kernel file, everything included, is ~7 MB; kernel to /init 0.33 s, stick mounted at ~0.9 s (QEMU/KVM).
- No GPU drivers or Mesa (tens of MB, per-vendor firmware): the firmware's framebuffer through simpledrm, SDL's
  software renderer. The emulator composites on the CPU anyway.
- SDL is patched for these images only (`boot/sdl-bare.patch`, applied to a separate SDL checkout; the desktop
  builds are untouched): kmsdrm without libgbm gives a dumb-buffer window framebuffer; evdev without libudev
  scans /dev/input and rescans on change. Both fill gaps SDL itself leaves (no software path, a "TODO" scan).
- x86 is built with `-msse2 -mfpmath=sse` (Pentium 4 and later): x87 extended precision would change float results.
- One FAT32 partition holds the boot files and `Data/` so the stick stays editable from Windows; logs go there too.
- UEFI: `video=efifb:auto` in the built-in command line, so the EFI stub picks the largest GOP mode (the panel's
  native one) instead of the firmware's boot mode, which was often small and 4:3: stretched by the monitor and
  too few lines for the scanlines (user, 2026-11-04). Cost: the CPU renders at native size (CRT ~8 ms at 1080p; above 2.2 Mpx it runs at 1/2).

## D-39 `screenAspect` for stretched screen modes; no CRT on the boot stick — DECIDED 2026-11-04 (user: "manually toggle it until we land on a proper ratio"; "for the boot Continuum, drop the crt filter")
- Port addition, not in the reference. `screenAspect=auto|4:3|5:4|16:10|16:9|21:9` in init.cfg: the monitor's
  physical shape. When a screen mode is stretched by the monitor (BIOS 1024x768 on a wide panel), the letterbox
  canvas becomes 480 x lh with lh = 270 x aspect x outH / outW, so the picture comes out right on the glass.
  `auto` (the default, and any value it cannot parse) is square pixels: the desktop builds are unchanged.
- Shift+F11 cycles it and rewrites that one line of init.cfg (F11 alone still toggles fullscreen). Manual because
  the monitor's scaling mode (stretch or keep aspect) is unknowable: EDID gives the panel's shape, not that.
- The mouse maps back to 270 lines (main.cpp pollInput). The service view stays square (host pixels).
- The boot stick's init.cfg is main.cpp's kDefaults with `crtFilter=false` (boot/build.sh extracts it): firmware
  framebuffers can be large and the CPUs these sticks target small.

## D-40 Raspberry Pi boot image: Raspberry Pi's kernel tree, vc4 KMS, one kernel8.img — DECIDED 2026-11-04 (user: "continue with the raspberry pi images"; Pi 3 onward)
- Kernel: Raspberry Pi's tree at tag `stable_20261103` (Linux 6.18.60, the PCs' version), not mainline: the Pi 5's
  RP1 (its USB), the Pi 4's VL805, dwc_otg and the SD controllers work there as on Raspberry Pi OS. Base is their
  `bcm2711_defconfig` with modules dropped (mod2noconfig), not tinyconfig: the SoC glue (clocks, mailbox, power
  domains, pinctrl) cannot be tested without hardware, so it is taken whole. Server/debug features, network and
  other filesystems are switched off in `boot/kernel-rpi.config` (13.2 → 10.5 MB gzip).
- One arm64 `kernel8.img` (4K pages) for Pi 3, Zero 2 W, 4, 400, 5, 500; the firmware unpacks its gzip.
- Display: vc4 KMS (`dtoverlay=vc4-kms-v3d`), the Raspberry Pi OS default on every model; the firmware's own
  framebuffer is legacy-only and has no Pi 5 path. HDMI at the monitor's EDID mode, HDMI audio through ASoC.
- Firmware files from raspberrypi/firmware 1.20260915 (bootcode.bin, start/fixup for Pi 3, start4/fixup4 for Pi 4;
  the Pi 5 boots from its EEPROM), full rather than the cut-down `_cd` ones: smaller, but documented for gpu_mem=16.
- Build: the emulator in an emulated linux/arm64 container (as the linux-arm64 zip, D-32), the kernel
  cross-built by clang (`LLVM=-16`) in the amd64 one: emulated it would take hours. The initramfs files are staged
  in the cache volume (`/cache/rpi/root`) so the second container sees them.
- Two dumb buffers, page-flipped (user, Pi Zero 2 W: "a black flicker which seems to match the frame rate"): SDL's
  software renderer clears then draws each frame, and vc4 scans out the buffer it draws into. The flip waits for
  vblank (SDL's own KMSDRM_WaitPageflip), so frames are vsynced. simpledrm accepts flips too (PCs use the same
  path, checked in QEMU); a driver that refuses them falls back to the old single buffer + DIRTYFB.

## D-41 First-boot resize: copy to RAM, repartition, reformat — DECIDED 2026-11-05 (user: "maybe the user wants to add more files and needs the whole space available")
- The image stays 64 MB; init grows partition 1 to the whole device on first boot. FAT32 cannot be grown in place,
  and must stay FAT (Pi firmware and UEFI boot only from FAT), so: files to RAM, MBR size field, `mkdosfs`, files
  back, `extlinux --install` on PCs (Debian's `syslinux` installer needs mtools + glibc's gconv modules; extlinux
  is one binary on the mounted partition, same 6.04). busybox mkdosfs leaves hidden sectors at 0: init writes the
  partition start into both boot sectors (BIOS boot reads it).
- Only our layout (partition 1, MBR type 0x0C, >64 MB unused after it); a power cut mid-way costs a rewrite of a
  stick that holds nothing of the user's yet. Copying back without `flush`, then one sync.
- Init logs its steps to /dev/kmsg; the PC kernel now timestamps its log (`CONFIG_PRINTK_TIME`, common fragment).

## D-42 Pi: the display scales the 480x270 picture; frame-rate log — DECIDED 2026-11-05 (user: mouse lag on Pi Zero 2 W, 4 and 5, "Can we not fix it?")
- Cause: Halcyon draws its own pointer, so it moves only as fast as whole frames are produced and shown. On a Pi the
  CPU scaled every frame up to the mode in software (1080p: ~16 MB written into display memory per frame), so
  frames missed vblank and the frame rate, and with it the lag, fell. Not a proprietary driver: vc4 and dwc_otg are GPL.
- Fix: in the SDL patch's dumb-buffer mode, a window smaller than the mode goes on a free overlay plane that the
  display scales (vc4 offers SCALING_FILTER "Nearest Neighbor"; set when present), letterboxed, over a black
  full-mode buffer on the CRTC. A blocking SetPlane swaps the two window buffers (vc4's commit waits for flip_done).
  Tried at window creation with a real SetPlane: a driver that refuses keeps today's path (window = mode size).
  SDL_HINT_MOUSE_NORMAL_SPEED_SCALE = window/shown width keeps the pointer's speed in screen terms.
- The emulator asks for that small window only when `C93_WINDOW_SCALE=1` (boot init sets it): stock SDL's KMSDRM
  would instead switch the monitor to the mode closest to the window (640x480), so the Linux zips keep 3x.
- `Video: N fps over 30 s, slowest frame M ms` every 30 s in continuum.log (host loop, not a hot path).
- KMSDRM_DirtySurfaces (SDL's reply to SetWindowSize/SetWindowFullscreen, called right after creation) resized the
  window to the mode; with a scaling plane it now leaves the size alone. Pi 5, before that fix: the plane was found
  (plane 107, nearest) but the buffers came out 1920x1080, 22.5 fps.
- Pi 4/5 sound: each HDMI port is its own ALSA card (vc4hdmi0/1) and one without a monitor refuses (ENOTSUPP,
  "Unknown error 524"); init sets ALSA_CARD to the connected port's card and notes it in kernel.log.

## D-43 XSound is jsfxr's synth; the APU is fit for music — DECIDED 2026-11-29 (user: "if there's anything wrong, not ok implemented or divergent, I need you to fix")
XSound was meant to be a near-exact port of jsfxr (github.com/chr15m/jsfxr, sfxr.me); the C# reference had
drifted far from it and the port copied the drift (D-21). Now `src/audio_xsound.cpp` runs jsfxr's
`SoundEffect.init / initForRepeat / getRawBuffer` expression for expression (in doubles, as JS), under the
unchanged PLAY format (docs/SOUND.md). This **breaks bit-exactness with the reference on purpose**.
User decisions: keep the format and its physical units; keep Continuum's extra waves, COMPLEX and the
phaser; loudness is jsfxr's gain `exp(volume) - 1` with no peak normalisation.

**Unit mapping** (k = rate x 8 = sub-samples per second; sliders go to jsfxr's formulas as they are):

| Continuum field (unit) | jsfxr internal |
|---|---|
| frequency (Hz) | `period = k / frequency` (frequency <= 0: +inf, so periodMax) |
| freqRamp (Hz per sample), freqDramp (Hz per sample^2) | additive, not jsfxr's multiplicative slide: each sample `ramp += dramp; frequency += ramp; period = k / frequency` (jsfxr's order: the slide's slide first) |
| freqLimit (Hz) | `periodMax = k / freqLimit`; the sound **ends** when the period passes it (jsfxr `enableFrequencyCutoff`). 0: `periodMax = 100000 x rate / 44100` (jsfxr's value at 44.1 kHz), clamped, not ended. The clamp also sets frequency = k / periodMax |
| envelopeAttack/Sustain/Decay (s) | `envelopeLength[i] = floor(seconds x rate)` samples |
| envelopePunch, vibratoDepth/Speed, arpeggioMod/Speed, dutyCycle/Ramp, repeatSpeed, flangerOffset/Ramp (bit 7), lpfFreq/Ramp/Resonance, hpfFreq/Ramp | p_env_punch, p_vib_strength/speed, p_arp_mod/speed, p_duty/ramp, p_repeat_speed, p_pha_offset/ramp, p_lpf_*, p_hpf_* |
| soundVolume | sound_vol: gain `exp(v) - 1`, masterVolume 1 |
| sampleRate (Hz) | synthesis runs at this rate (jsfxr always runs at 44.1 kHz and averages down by floor(44100/rate), wrong for 48 kHz); identical at 44.1 kHz |
| bitDepth | output quantisation only (below) |
| waveType 0 SINE, 3 SQUARE, 7 SAWTOOTH, 50 NOISE | jsfxr SINE, SQUARE (+-0.5 with duty), SAWTOOTH (duty-skewed: duty 0 gives a triangle), NOISE (32 values refilled each period, indexed by phase) |

**Changes from the reference / D-21** (each a fix towards jsfxr unless marked Continuum):
- Oscillator: integer phase per sub-sample with `iperiod = max(8, floor(period))`, `fp = phase / iperiod`,
  instead of a float time with fmod (it drifted and lost precision on long notes). Every periodic wave,
  extras included, runs on that phase; extras with fixed-Hz parts use sub-sample index / k as time.
- SQUARE is +-0.5 with duty (was +-1, no duty); SAWTOOTH is jsfxr's duty-skewed one (was a plain rising
  saw); NOISE is jsfxr's pitched buffer (was white noise per sub-sample). jsfxr fills its 32 noise values
  at the start of every sound, whatever the wave.
- Duty: `dutyCycle = 0.5 - duty x 0.5`, slide `-ramp x 0.00005` per sample, clamped 0..0.5 (was: started at
  the raw value, clamped 0..1; only a repeat used 0.5 - d/2). Extras that read the duty get the slider
  back, `1 - 2 x dutyCycle` (0..1, equal to the field at the start; its ramp moves it by +ramp x 0.0001).
- Vibrato modulates the period, only when depth > 0 (was the frequency).
- Arpeggio: one jump at absolute sample t >= arpeggioTime, `period *= mult` (mod > 0 raises the pitch),
  off when speed == 1 (was: repeated every arpLimit samples, on the frequency, so inverted). The jump is
  compared with absolute t also after a repeat (jsfxr quirk, kept).
- freqLimit ends the sound (was a clamp); limit 0 clamps at jsfxr's periodMax.
- Flanger (bit 7): feed-forward (the buffer stores the sub-sample, adds the delayed one), offset slides once
  per sample, delay `|floor(offset)|` capped 1023 (was feedback, per sub-sample). At offset 0 jsfxr adds the
  sub-sample to itself: every sound is x2 there, part of jsfxr's loudness (why its square is +-0.5).
- High-pass ramp once per sample when `flthp_d != 0`, floor 0.00001, ceiling 0.1 (was per sub-sample,
  floor 0). The low-pass already matched (per sub-sample).
- Envelope: jsfxr's stage logic (`++elapsed > length[stage]` advances; past stage 2 the sound ends). A
  0-length stage makes jsfxr's 0/0 NaN for one sample, which comes out as 0 (as JS's `NaN & 0xFF`). The
  float clock that stalled at 2^24 samples is gone.
- Repeat: jsfxr's initForRepeat (frequency, slides, duty, arpeggio); Continuum also restarts the phaser (kept).
- Output: no peak normalisation; jsfxr's quantisation of the output only, clamped (was: every sub-sample
  bit-crushed, COMPLEX twice, and the int16 cast wrapped). 16 bits `floor(s x 32768)`; other depths
  `floor((s + 1) x 2^(b-1))` clamped 0..2^b-1 then back to int16 (8 bits = jsfxr's 8-bit WAV); depths
  outside 1..16 render as 16.
- A sound longer than 60 s (or endless) is cut at 60 s (`kXSoundMaxSeconds`); before, the APU died.
- COMPLEX (Continuum): the weight byte is in percent, 0..255 (was byte % 100, so 100 meant 0); a nested
  COMPLEX member still gives 0; duplicates and invalid types still halt the machine (D-16).
- Extras (Continuum), on the phase base: CLIPPEDSINE clips at 1 - duty; HALFSINE; PULSEWAVE +-0.5 (as SQUARE)
  with the duty as its high part; TRIANGLE; RAMPWAVE (rises for the duty, then falls); REVERSESAWTOOTH;
  BREAKER (its two-period shape from a period counter); TAN clamped +-1; EXPONENTIAL `2^sin - 1`;
  WAVEFOLDING folds at +-duty and keeps the sign (the reference folded the negative half positive);
  WHISTLE: sine with a 5 Hz, +-5% pitch wobble (the reference multiplied a 5 Hz wobble into the time, a
  growing chirp); ORGAN (1, 1/2, 1/4 at 1x, 2x, 4x); FORMANT (fixed 730/1090/2440 Hz partials, by time);
  RINGMODULATION by a sine at duty x the note (was duty as 0..1 Hz); LFO: white noise with a duty x 20 Hz
  tremolo (was 0..1 Hz); WARPEDSINE: phase modulation by a sine at note / 4 (was +-0.5 Hz added to the
  frequency, a drift); FRACTALSAWTOOTH: centred saw x (1 + 0.5 sin at note / 10); DETUNEDSINE: plus a
  phase-continuous sine at 0.995 x (was 0.995 x f x t, which drifted); PHASEDISTORDETSINE: Casio-style
  phase distortion, knee 0.5 - 0.45 x duty (duty 0: plain sine; the reference was a 0.1 Hz time warp);
  PINKNOISE: Paul Kellet's economy filter on white noise (was w / (1 + w^2), not pink); GAUSSIANNOISE:
  sigma 0.5, log(0) guarded. Noise extras draw per sub-sample from the sound's generator.
- Phaser (bit 6, Continuum): kept as it was (feed-forward, offset slides per sub-sample, x1024), in
  doubles, the delay index capped instead of throwing.

**APU** (`src/audio.cpp`):
- Each PLAY plays its own definition (was: the last PLAYed one for all that piled up). PLAY copies the
  parsed definition into a fixed 64-entry queue under a short lock and signals a condition variable; no
  allocation on the CPU thread (XSoundParams is fixed-size now: COMPLEX is a 26-entry array). Reading a
  full definition costs ~20 ns.
- The APU thread wakes on the signal (was a 10 ms poll). Sounds PLAYed together (until none is newer than
  0.3 ms, 2 ms at most) are bound with one SDL_BindAudioStreams, so they start in the same device buffer.
- Sounds are synthesised while they play: each voice's SDL stream has a get callback that renders what
  the device asks for (the first 1024 samples are primed on the APU thread). PLAY never waits for a whole
  sound.
- Nothing kills the APU any more: a sample rate outside 8000..48000 or a 65th voice (`kMaxVoices` = 64,
  was MonoGame's 256) drops that sound with a WARN (once per cause); more than 64 PLAYs before the APU
  wakes drops the extra ones, logged once per episode.
- shortcut: start jitter is one device buffer (SDL's, 10-21 ms) and frame-to-frame timing follows when the
  CPU thread PLAYs; sample-accurate rows need a fixed latency with silence padding; add it if the tracker
  needs it.

**Left divergent from jsfxr, and why:** additive Hz slides (the format's unit); synthesis at the sound's
rate, so jsfxr's per-sample slider timings (repeat, arpeggio time, vibrato speed, duty slide, filter ramps)
run at rate/44100 speed for other rates (jsfxr's own 22050 path averages pairs of 44.1 kHz samples; its
48000 path is broken); the 60 s cap; NaN fields render deterministically, not as JS would (a NaN period is
8 sub-samples).

**Verified:** `tests/xsound.cmd`: `tests/jsfxr/vectors.js` renders 59 definitions with sfxr.js itself
(vendored unchanged; Math.random replaced by .NET's Random seeded per case; jsfxr's period fields made
accessors for the additive slide); `conformance --xsound` replays them: 698,626 samples, 0 differ (no libm
tolerance was needed, MSVC vs node 24). 3 refused definitions refused. 56 extras cases (other waves, COMPLEX,
phaser, bit depths, the 60 s cap) are golden: `tests/jsfxr/golden.txt` holds the C++'s own sample count and
FNV-1a per case (self-consistency only; another libm may need `xsound --bless`). The C# oracle's
`--xsound` (tests/oracle/Audio.cs) is retired.

## D-44 Halcyon's memory map makes room for Scribe — DECIDED 2026-11-30 (user: "extend the OS's simple notepad")
- Scribe (the editor that replaced the Reader, `hal_edit.c`) grew the OS image from ~171 KB to ~257 KB, past the
  old 0x03FFFF limit. New map (`bootproto.h`, `hal_core.h`): image 0x000000-0x046FFF; Scribe's background-tab stash
  (12 KB), undo bytes (6 KB), clipboard (2 KB) and line table (6 KB) at 0x047000-0x04D7FF; the C stack keeps
  0x04D800-0x04EFFF (6 KB; Halcyon's deepest locals are under 2 KB). The stack top (0x04F000) is unchanged.
- Guard: Scribe refuses to open (toast) if `__heap_start` passes 0x047000, so a later image growth fails loudly
  instead of overwriting tabs.
- Typing reads key states with a US layout, not the typed-character buffer: reading that buffer halts the machine
  on any char above 255 (a reference quirk, ints_input.cpp), which an always-listening OS editor would hit.
- The shared 5x7 font moved to `Data/filesystem/lib/pixfont.h` (PHOSPHOR, AFTERGLOW, Scribe) and gained real
  lower case (`gx_lower5`); Scribe also swaps in real `{ } ~` where PHOSPHOR keeps icons.

## D-45 Desktop stacks and a roomier OS memory map — DECIDED 2026-11-30 (user: "shortcut on desktop ... expanding drawers")
- Shortcuts live only in stacks (drawers on the desktop), never loose, to save space as asked. Table (`Desk`, 3300
  bytes) at 0x07F000, the unused gap between the boot selector's stack top and the mailbox: the OS image had no room
  for it. Programs may write there, so Halcyon reloads `halcyon.desk` at every start; the file is the truth.
- The C compiler emits ~80 bytes per line, so the stacks code (~30 KB) did not fit under 0x047000. Fonts use 5.5 KB of
  their 32 KB, so: fonts in 1/3/4 KB slots at 0x050000 (toast if one outgrows its slot), Scribe's stash/undo/lines at
  0x052000-0x057FFF, its clipboard at 0x06F800 (after the canvas), the C stack in the free 0x04F000-0x04FFFF (top
  0x050000, 4 KB; Halcyon needs under 2 KB) and the image may reach 0x04EFFF (`OS_IMAGE_END`; Scribe refuses and
  boot toasts past it). shortcut: ~3.5 KB of image left; next growth needs code moved out or a smaller font/listing area.

## D-46 Lua as a built-in language (INT 0 0xC3) — DECIDED 2026-11-30 (user: "implement a LUA compiler ... its own interrupt")
- Not in the reference. A host-side compiler (`src/lua.cpp`) translates Lua to C and reuses the machine's C
  compiler and assembler, so Lua gets the same code generator, loader and run path as .c; a new interrupt 0xC3
  mirrors 0xC2's registers. The C path itself is unchanged (shared `buildCText`).
- Integer-only numbers (31-bit, tagged): the machine's C has no floats. `/` floors like `//`; sin/cos take degrees
  and return x 1024. No goto, coroutines or pcall: errors cannot unwind the C call stack (no longjmp), so a flag is
  checked after every call and at loop ends and the program ends with a message box.
- The guest runtime is a file in Data/os/lua (not embedded like cc_runtime.inc): it is too big for one MSVC string
  literal and stays readable and editable from inside the machine.
- Garbage collection is mark-and-sweep, only at safe points (function entry, loop ends), with every Lua value in
  a scanned value stack; strings are interned.
- shortcut: `pairs`/`ipairs` in a `for` are compiled inline; a program that redefines them is not seen there.

## D-47 R36S clone: Continuum 93 as a libretro core, copy-to-card package — DECIDED 2026-11-30 (user: "something portable that you only need to copy to the SD card and a restart makes it work")
- The user's "R36S" is a clone: HiChip HC1600A, one MIPS32r2 74Kc core, 256 MB, 640x480, digital buttons only, a
  closed and integrity-checked vendor frontend (`rkgame`) that only runs libretro cores from `cubegm/cores/`.
  Device notes: the sibling repo R36S-Handheld-OS, docs/06 (integration guide). ARM R36S firmwares do not apply.
- Deliverable: `dist/continuum93-r36s.zip`, an SD card tree copied over the card's root, then a restart:
  `libemu_continuum.so`, the Data it needs, one launcher per program (each game, and Halcyon as a "game" that opens
  the others), a README (steps, undo, buttons). Built by `build r36s`, and part of `build all` and the package.
- The card tree only adds files; it never overwrites one (the card may already be modded). The vendor files we
  must change (`cores/config.xml`, `cores/filelist.xml`, the host folder's `filelist.csv`) are amended in place
  from a PC by `c93-setup/install.sh|.cmd` (user: "a differential update is best"): only missing lines are
  appended, config.xml takes our `<core>` block whole, bytes (BOM, CRLF) are kept; uninstall removes exactly our
  lines. The console runs nothing of ours before the core is registered, so the PC is the only place for it.
  Host folder: ATARI (9-row vendor list) unless the probe shows a separate CONTINUUM system works.
- Isolation: device files live in `r36s/` (toolchain, build script, setup scripts, vendor files as test data,
  probe); the shared
  code gains `src/libretro.cpp` behind a CMake option that is off by default. Other builds do not change.
- Toolchain: crosstool-NG 1.29, GCC 15 (C++20, musttail), glibc 2.19 (the device has 2.20), Linux 4.4 headers,
  static libgcc/libstdc++; the build fails if the core needs a glibc symbol newer than 2.20.
  The core exports only `retro_*` (version script): a host with its own libstdc++ cannot capture our calls.
- Order: (1) a probe core answers which way into the menu works, the pixel format, the folders the frontend
  reports and the chip's speed; (2) the libretro build, tested on the desktop; (3) on the device.
- Halcyon gets pad control on every platform, inside Halcyon (the emulator is unchanged): pointer, click,
  right-click. Text entry (an on-screen keyboard) is a later round.
- Content is a `.c93` launcher (first line: a guest path, or `halcyon`); the core writes it into the boot mailbox
  with `BOOT_DIRECT_MAGIC` before the CPU starts and the boot selector runs it with no menu, then shuts down, so the
  frontend's list comes back. No new interrupt; the desktop never writes the magic.
- Data lives in `<card>/Continuum93/Data` (found by walking up from the launcher, else the system folder), so the
  core needs no knowledge of where the frontend keeps cores. The log goes next to it.
- Pad buttons stay positional (Xbox): on the handheld's Nintendo-style face, B (bottom) is Halcyon's click.

## D-48 R36S clone: a Continuum-only card — DECIDED 2026-12-01 (user: "no previous OS, no nothing ... install what we minimally need on an empty micro SD card")
- Off limits stay: NOR/`HCFOTA.bin`, and no re-encoded kernel (the sibling R36S-Handheld-OS can rebuild
  `advapi32.dll`'s initramfs, proven on hardware, but nothing here needs it).
- The hook is on the card. The kernel's initramfs `S99app` (decoded by the sibling) waits for `/media/*/cubegm`,
  runs `crc_validator` on the 18 `AcXtrnal` files (a mismatch parks the boot forever), decrypts `driver.so` and
  `rkgame` to `/tmp/cubegm`, bind-mounts the card's `rootfs/{lib,usr,bin,sbin,etc}`, turns on swap from
  `cubegm/pagefile.sys` (if that fails it never goes on), then `icube.sh` starts `icube` (-> `rkgame`) and runs
  `init -q`, which reads the **card's** `rootfs/etc/inittab`. Ours respawns `cubevol` and `Continuum93/start.sh`,
  which kills `icube`/`rkgame` and runs `c93host`.
- `c93host` (`r36s/exclusive/host.c`) is a ~150-line libretro frontend. It calls the vendor's `driver.so` exactly
  as `rkgame` does (`video_driver_setting({mode,1,1,640,480})`, `video_drivers_init`,
  `video_driver_disp_frame(data,w,h,pitch)`, `sound_driver_init(1,rate,2)`, `sound_driver_playframe(data,frames)`;
  colormode 3 = XRGB8888, 1 = RGB565). It reads the pad from `cubevol`'s SysV shm
  (`ftok("/tmp/joy_key",0x61)`, 8 bytes). The bit-to-button table is inferred from the SNES shift-register order,
  and the host logs every mask so one button walk confirms it.
- The card holds only the vendor files the boot loads or verifies (copied from the user's own stock card by
  `make-card.sh`; never shipped): both kernel/AVP/DTB name sets, the 18 integrity files, the glibc that
  `/lib` becomes, `cubevol` and its 4 libs, and busybox copies for each command used after `/bin` is replaced.
  About 190 MB, 128 MB of it swap.
- Kept on purpose: `cubevol` (the GPIO pad scan, volume, brightness, battery and power-off). Replacing it means the
  sibling's `joy_producer.c`, which is not yet tested on hardware. `rkgame` must stay on the card (integrity list)
  but never runs past its first second.
- Replaces the earlier `setting.xml` autorun idea, which would keep the vendor menu as the host.

