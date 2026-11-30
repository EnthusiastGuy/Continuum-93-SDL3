# Lua on the Continuum 93

The machine builds `.lua` files the way it builds `.c` files: a build interrupt compiles the source on the
host side and loads machine code into RAM, then the operating system calls it. Lua is not in the C#
reference; it is a Continuum 93 SDL3 addition (D-46).

| | |
|---|---|
| Interrupt | `INT 0, 0xC3` (Build Lua). Registers as for 0xC2: reg+1 path in, run address out (0xFFFFFF on failure); reg+4 error count |
| Compiler | `src/lua.cpp`: Lua source -> C |
| Runtime | `Data/os/lua/luart.c`: guest C, put in front of the generated C |
| Then | the machine's own C compiler and assembler, as for `.c` |
| Runs from | Halcyon (double-click, desktop stacks), Q OS (Enter), the boot selector's run request |
| Errors | compile errors go to the log (`Lua: file.lua:12: ...`); runtime errors show a box with the Lua line, Enter returns to the OS |
| Test | `Data/filesystem/tests/lua-selftest.lua` (91 checks; writes `tests/lua-selftest.txt`) |
| Example | `Data/filesystem/programs/lantern/lantern.lua`, a four-world platformer |

Set `C93_LUA_DUMP=<folder>` to keep the generated C of every Lua build there.

## The language

Lua 5.4 syntax and semantics, with these differences:

- **Integers only**: numbers are 31-bit integers (-1073741824 .. 1073741823); a literal like `1.5` is a compile
  error. `/` and `//` both divide and round down; `%` follows the divisor's sign; `^` is integer power.
  `math.sin(deg)` and `math.cos(deg)` take degrees and return the result x 1024. `math.random()` with no
  arguments returns 0 .. 999999.
- **Strings** are byte strings. `string.find` is a plain search (no patterns); there is no `gsub`, `match`
  or `gmatch`. `string.format` knows `%d %i %s %x %X %c %%` with `-`, `0` and a width.
- **Not supported**: `goto` and labels, coroutines, `pcall`/`error` handling (an error ends the program
  with its message), `require`/modules, `os`/`io` libraries, metamethods other than `__index`, `__newindex`,
  `__call` and `__tostring`.
- `pairs(t)` and `ipairs(t)` written directly in a `for` are compiled inline (a redefined global `pairs`
  is not seen there).
- `<const>` and `<close>` are accepted and ignored.

Everything else is there: locals and globals, closures with real upvalues (a fresh one per loop iteration),
varargs and `select`, multiple results, tables with array and hash parts, `#`, metatables for classes and
inheritance, `tostring`/`tonumber`, `table.insert/remove/concat/sort/unpack`, `string.len/sub/upper/lower/
rep/reverse/byte/char/find/format` (also as methods: `s:upper()`), bit operators, `collectgarbage("count")`.

## The machine

Drawing goes to the current target page (`target(n)`, default 0) unless a call ends with a page number.
Every program starts with 3 clear video pages, all visible; page 0 is opaque, colour 0 is see-through on
the pages above it.

| Call | |
|---|---|
| `pages(n)`, `target(p)`, `layers(mask)` | video pages, the default page to draw on, which pages show |
| `cls(c [,p])` | clear a page |
| `rect(x, y, w, h, c [,p])`, `rectline(...)`, `rrect(x, y, w, h, r, c [,p])` | filled, outlined, rounded rectangles |
| `line(x1, y1, x2, y2, c [,p])`, `pset(x, y, c [,p])` | |
| `circ(x, y, r, c [,p])`, `circfill(...)` | |
| `pal(i, r, g, b [,p])` | set a colour (all pages when p is left out) |
| `text(s, x, y, c [,p [,big [,outline]]])` -> width, `textwidth(s [,big])` | 8x8 font, or 9x15 when `big` |
| `image(art, map)` -> img | builds a sprite from rows of characters (new lines or `\|` between rows; `map` turns a character into a colour, anything else is 0) |
| `draw(img, x, y [,p [,flip]])` | draws a sprite, mirrored when `flip` |
| `flip()` | shows the frame, waits for the next 1/60 s and reads the keyboard |
| `key(code)`, `keyp(code)` | held / pressed this frame; codes in `keys` (`keys.left`, `keys.space`, `keys.z` ...) |
| `btn(name [,pad])`, `btnp(name [,pad])` | a controller button held / pressed this frame, on pad 0..3 or any: `up down left right a b x y lb rb lt rt start back` (the left stick also drives up/down/left/right) |
| `pads()` | how many controllers are connected |
| `mouse()` -> x, y, buttons | |
| `millis()` | milliseconds since power-on |
| `sfx(wave, hz, sustain, decay, volume [,slide, duty, punch, attack])` | one XSound voice (waves as in docs/SOUND.md: 0 sine, 3 square, 4 pulse, 5 triangle, 7 saw, 50 noise) |
| `readfile(path)` -> string or nil, `writefile(path, s)`, `fileexists(path)` | paths from the file system root |
| `print(...)` | text lines on the top page |

## How it works

- Values are 32-bit words: odd = integer (`n * 2 + 1`), 0 nil, 2 false, 4 true, anything else a pointer to a
  string, table, function or upvalue box. Integer `+ - & | ~ < <=` are inline C with a slow path call.
- Every Lua local and temporary lives in a value stack (`R[i]` in the generated C), which the mark-and-sweep
  collector scans. It only runs at safe points (function entry, loop ends), where no half-built C
  expression holds a value; calls are always C statements that leave their result in a register.
- Strings are interned, so equality and table keys compare pointers.
- The machine cannot unwind its call stack (no longjmp), so an error sets a flag that generated code checks
  after every call and at every loop end; the program returns to `main`, which shows the message.
- Memory: the heap runs from the program's end to 0xD00000 (the C stack and video pages are above).
