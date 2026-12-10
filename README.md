# gta6-blinker

Indicators that follow the navigation for **GTA 6** on a jailbroken PS5.

When the navigation says "turn left" or "turn right", the game itself sets the matching
indicator of the vehicle you are sitting in. No button press, no automation from outside: the
mod is a small piece of code **inside the game** that reads the navigation display and switches
the indicator through the same game function the game itself uses for it.

After installation no running payload is needed any more. The mod hangs in the game and works
on its own until GTA 6 is closed.

| | |
|---|---|
| Game version | **01.002.001** — all addresses are fixed, other versions do not work |
| Console | PS5 with jailbreak and `elfldr` (port 9021) |
| Status | 09.12.2026 — **tested while driving**, both sides correct, runs on its own without any further payload |

## Installation

**Two ways. Pick one — never both at once.**

| | What it is | Best when |
|---|---|---|
| **XML patch** | `PPSA38500_gta6_blinker.xml`, applied by a patch loader at game start | You already use a patch loader such as ps-patch-system. **Recommended:** nothing is written into a running game, so the whole class of crashes that way cannot happen, it survives every game start, and you turn it on and off in the patch list |
| **Payload** | `gta6-blinker.elf`, sent to the running game | You have no patch loader, or you want to change the fraction through a settings file |

Both are in the [Releases](../../releases) and both contain the same block of code.

### The XML patch

**You already have a `PPSA38500.xml`** (from VI-Patch or other patches): open it, paste the whole
content of `PPSA38500_gta6_blinker_block.xml` in just before the last line, `</Patch>`, save it,
turn **Indicator follows the navigation** on in the patch list and restart the game.

**You have no XML yet:** use `PPSA38500_gta6_blinker.xml` as your `PPSA38500.xml`. For
ps-patch-system the folder is `/data/user/patches/xml_prospero/`. Turn the patch on and start
the game.

The patch declares `AppVer="01.002.001"`, which a patch loader matches against the game's own
`contentVersion` from `sce_sys/param.json`. That was checked against a real installation and it
matches; if your copy reports a different version, the loader will skip the patch, and the
addresses would be wrong for it anyway.

The fraction is fixed at 80 percent in the patch and the run-on at one second; a patch cannot
read a settings file. There is no log either. If you want to change the values, build it yourself with
`tools/mkxml.sh` — the two numbers are at the top of that script.

### The payload

**Requirements**

| | |
|---|---|
| Console | PS5 with jailbreak and a running `elfldr` (listens on port **9021**). Tested on firmware 9.60 |
| Game | GTA 6 in version **01.002.001**. All addresses are fixed — **other versions do not work** and should not even be tried |
| Other | A computer or phone on the same network from which you can send a file to the PS5 |

**Step by step**

1. **Save your game.** The mod writes into a running game. On the first try
   that is part of it.
2. Download `gta6-blinker.elf`.
3. **Start GTA 6 and get into the game** — do not stay in the menu. Then **wait two minutes**:
   a freshly started GTA 6 is deliberately left alone for 120 seconds, because reading too
   early reliably crashed it in earlier attempts.
4. **Send the file to the PS5**, port 9021. The shortest way, on any computer with
   `netcat`:

   ```bash
   nc <PS5-IP> 9021 < gta6-blinker.elf
   ```

   Any other tool that sends payloads to the `elfldr` works just as well — a
   payload sender on your phone, the PS5 Payload Manager, or the PS5Upload engine:

   ```bash
   curl -s -X POST "http://<Server-IP>:19113/api/payload/send?host=<PS5-IP>&port=9021"      --data-binary "@gta6-blinker.elf" -H "Content-Type: application/octet-stream"
   ```

5. **Watch for the notification.** The console briefly shows "Indicators on, from 80% of the announced
   distance". From now
   on it blinks.
6. **Drive.** Set a navigation destination and set off. Once four fifths of the way to the turn are behind you, the
   indicator is set on the side the navigation announces.

**Switching off:** send the same file **once more**. The console reports "Indicators off".
A third time switches on again.

**After GTA 6 is closed the mod is gone.** The game itself is not modified, nothing stays
on the console permanently, and a save game cannot be broken by the mod.

### What you should know first

- **Up to v1.2.1 some cars stayed dark. v1.2.2 lifts the game's block first.** The game keeps a
  mask of blocked lights for every car, and its light switch drops an ordinary request for a
  blocked light in silence - which is what the indicator function makes. Seen on 10.12.2026 in
  a car where the indicator stalk had been used by hand: both indicators off and blocked, and
  nine calls of the mod in three minutes went nowhere. The block now clears those two bits
  right before it calls, and the same car blinked. That it is the stalk that sets the block is
  the likely reading, not a measured one.

- **Where it lives, and what it cannot live with.** The mod needs 541 bytes of code and
  28 bytes of state; measuring takes up to 128 bytes more. Both sit in ranges picked from the modding scene's shared memory map,
  `src/caves.map` in [VI-Patch](https://github.com/ZiZc3/VI-Patch):

  | Ours (RVA) | What for | Who else claims it |
  |---|---|---|
  | `0x8F6A940`–`0x8F6AB60` | the block, 541 bytes | nothing in the map today, but [#178](https://github.com/ZiZc3/VI-Patch/issues/178) proposes the gyro's `.text2` for `0x8F6A940`–`0x8F6AB0A` — almost exactly these bytes |
  | `0x8F6AFE0`–`0x8F6B000` | the chain cave, 10 bytes | nothing — the gap between "Custom radio" and "Freecam" |
  | `0xE7C5518`–`0xE7C5600` | the whole 232-byte gap: 28 bytes of state at `0xE7C5520`; the measuring mode (see below) keeps a thread table of up to 128 bytes at `0xE7C5540`, and the test builds use the bytes behind it | nothing |

  The three ranges are filed with that map in [PR #244](https://github.com/ZiZc3/VI-Patch/pull/244).
  Until it is merged they are claimed by this mod's own say-so only.

  So it **does** work together with VI-Patch and its patches, and with CheatRunner. It does
  **not** work together with the mods that claim large parts of that area wholesale:
  **ViceTuner** (and its frame generation), **LPZ Framegen**, **vice-mod-menu-ps5**, **rawaim**
  and **GTA VI TR**. Every VI-Patch patch has the same limitation with those.

  **It does work together with [GTA6-Remote-Engine-Start](https://github.com/Diner0l/GTA6-Remote-Engine-Start).**
  That was checked, not assumed: its released patch was disassembled and every address it touches
  compared against ours. It hooks `0x707C21D` (the `vmovups` further down the same function), its
  code sits at `0x936B3C0` and `0x936B9A0`, and its state is one struct at `0xEBC5E40`. Hook,
  code and state are each disjoint from ours.

  That mod is also the proof that our state lies in memory the game lets us write at runtime: it
  keeps its own state 0x920 bytes above ours, in the same region, and it is released and working.

  The five bytes at `0x707C1FB` can only belong to one mod, and the `ncall` of gta6-phone wants
  the same ones. LeonidaLoader and VI-Patch's loader are said to use this tick as well; that is
  **not verified here**, so treat it as likely rather than certain.

  Until 09.12.2026 this mod sat at `0x8F6A000` with its state at `0x8F69340` — bytes that belong
  to First person, Own block loader, No clothing, rawaim and CheatRunner. It ran anyway, which
  only means those mods did not actually use their spot. There was no relying on it.
- **Metric or imperial makes no difference.** The mod never compares the distance against a
  number of metres, because it has no way of knowing which unit the field is in. It remembers
  how far away a turn was when the navigation announced it and blinks once four fifths of that
  distance are behind you. Whatever unit the game counts in cancels out.
- **Single player only.** Such an intervention has no business in GTA Online.
- **No guarantee.** Writing code into a running game can crash it. With
  this mod it holds, but the responsibility is yours.

### Settings

| | |
|---|---|
| Fraction | If `/data/gta6-blinker/percent` contains a number, it is the fraction of the announcement distance at which the indicator comes on. Without the file: 80 — the navigation announces at 130 to 145, so the indicator comes on around 110 of whatever the game counts in. A **0** always switches off, and 100 means as early as the instruction appears. An old `meter` file from v1.1 or earlier is ignored |
| Log | `/data/gta6-blinker/blinker.log` — shows what happened during hooking and unhooking |

### If it does not blink

| Observation | Cause |
|---|---|
| No notification on the console | The `elfldr` is not running or listens on a different port |
| Notification "GTA 6 is not running" | The game was not open. The payload waits up to ten minutes for it |
| Notification appears, but it never blinks | Up to v1.2.1: the game had blocked the indicators of that car (see above), take v1.2.2. If it still happens, stay in the car, run `gta6-blinker-leuchten.elf` and send `/data/gta6-blinker/leuchten.log` in an issue. Or v1.2, whose fraction never triggered: take v1.2.1. Or the wrong game version: check that it is **01.002.001** |
| "code could not be written" | That is v1.2's payload, which could not install at all. Take v1.2.1 |
| "waiting for the game to run" | The game is paused, in a menu or in the background. Go back into the game; the mod hooks by itself within two minutes. Up to v1.2.3 it gave up at once with "game time counter does not run as expected" |
| "page ... could not be made executable" | Seen once, cause unknown. Nothing was written; load the payload again |
| It blinks once and then no more | Another mod has laid itself over the same spot |
| The game crashes | A second mod at the same spot, or loaded too early (wait the two minutes) |

## Building it yourself

Only necessary if you want to change something. With the
[ps5-payload-dev SDK](https://github.com/ps5-payload-dev/sdk):

```bash
bash payload/build_wsl.sh
```

The script first uses `tools/asm.sh` to build the game code from [`payload/asm/blinker.S`](payload/asm/blinker.S)
into `payload/blinker.h` and then the payload. The results are `payload/gta6-blinker.elf` and
the reader `payload/gta6-blinker-leser.elf`.

The XML patch is built separately:

```bash
bash tools/mkxml.sh
```

That assembles the same block with the threshold and the run-on as immediates, assembles the
chain cave and the five bytes of the call site **at their final addresses**, and writes the two
XML files. Every jump distance comes from the assembler, none is computed by hand, and the
script refuses to write anything if the block would run past its reservation.

## How it works

### The two fields that matter

GTA 6 keeps the current navigation instruction at **fixed addresses** — the same ones at every
game start, because the game always loads at `0x400000`:

| Address | Contents |
|---|---|
| `0xB30AD00` | int32, id of the instruction |
| `0xB30AD28` | float, distance to the instruction. Exactly 0 while none is running. **The unit is never relied on** — see [the fraction](#the-fraction) |
| `0xB30AD10` | the same distance as text, as it appears above the map (`"108 m"`) |

The ids, read off the game:

| Id | Instruction | | Id | Instruction |
|---|---|---|---|---|
| 1 | Turn right | | 2 | Turn left |
| 3 | Keep right | | 4 | Keep left |
| 7 | (right) | | 6, 8 | (left) |
| 9 | (U-turn to the right) | | 10 | U-turn to the left |

**Odd means right, even means left.** The pairs are ordered by kind of instruction
(1/2 turn, 3/4 keep, 9/10 U-turn), and that is why the rule also holds for the ids whose
instruction text is not yet assigned. **10** was read off in the game on 08.12.2026
("U-turn to the left", a U-turn) and confirmed the rule; **9** is then the U-turn to the
right, not yet seen.

**Stumbling block:** the id is *not* reset when no route is running — it stays at
the last value. Only the distance is reliable: it then reads exactly `0.00`.
The mod therefore decides by the distance, not by the id.

### The path to the vehicle

Copied from the game function "vehicle of the character" (`0x719F040`), which does not use the
handle passed to it at all but reaches into a global itself:

```
[0xE0DBCB0]            holder of the player character
  +0x9C                handle of the character
0x411560(handle)       handle -> object (table lookup, 0x4B bytes, no stack and no side effects)
  +0x10 bit 5 and +0x8A8 != 0 ? +0x8A8 : +0x8B8     the vehicle
```

This path was **recomputed by reading** and checked against the vehicle pointer that the same
game delivers through three real function calls: same result. From the vehicle pointer,
`0xC962F0(vehicle, &out16, 2)` makes the 16-byte handle that the indicator function expects.

### How the indicator is set

Through the game function that the game itself uses for it:

```
0x71B07F0   SET_VEHICLE_INDICATOR_LIGHTS(handle [2 argument slots], side, on)
            side 1 = left, side 0 = right;  "off" needs both sides
```

It is called like a script function: `rdi` points to three fields — pointer to the
argument slots, pointer to the result, number of slots (here 4, the handle takes two).
The function overwrites the argument slots, so they are refilled before every call.

**One call is enough — the game keeps blinking by itself.** The mod therefore only calls when
the target state changes, not continuously.

> **Dead end, so nobody walks it twice:** in the vehicle object there are the side (`+0xA7E`,
> 10 = left, 11 = right) and an indicator bit (`+0xC6`, bit 2), plus a copy of the side via
> `+0xA38` at `+0x8E`. They can be written, the values even stay — but on screen
> **no lamp** lights up. These fields are only display at the end of the chain, not the switch.

**Before the call the block lifts the game's block on the two indicators.** The function above
does little itself: it resolves the handle, fetches the car's light object with `0x1217640`
(a table lookup on the number at `+0x9C` of the car) and hands over to the switch all vehicle
lights go through, `0x68BF90`. That switch keeps two masks in the light object, the state at
`+0x20` and the blocked lights at `+0x28`, and an ordinary request for a blocked light returns
without doing anything. Only a caller that passes its override flag (`r8`) gets through, and
sets or clears the block itself (`r9`). The indicator function passes neither. So the mod
calls `0x1217640` itself and clears bits 14 (right) and 15 (left) of `+0x28` with one
`lock and`, then calls the function as before.

```
light object +0x20   u64 state: one bit per light, 14 right indicator, 15 left, 16 hazard
             +0x28   u64 blocked lights: ordinary requests for these are dropped
             +0x6C   u32 count, +0x70 list of this car's lights, 0x28 bytes each
             +0x14   u32 count, +0x18 queue of requests waiting for a light, 0x78 bytes each
```

`gta6-blinker-leuchten.elf` reads all of this for the car you sit in and writes nothing.

Which bit belongs to which indicator is the game's numbering, kept in a table of the switch
(`0xD056528` number of groups, `0xD056530` the groups, 0x90 bytes each: 16 one-byte keys, then
16 pairs of name and number). The payload looks the two names up there when it installs -
the names the indicator function itself passes on, at `0xA259478` (left) and `0xA25947C`
(right) - and writes the resulting mask into the `lock and`. Found so far: 15 and 14.

### Hooking in

Hooking happens in the **script tick**: the game function "player character" (`0x707C1D0`) calls
a lock function at `0x707C1FB`, and exactly there game functions can be called safely — before
the call, i.e. before any lock is held. This 5-byte call points instead to
a 10-byte chain cave: first the indicator block, then on to the previous target.

| Address | Contents |
|---|---|
| `0x936A940` | Indicator block, 541 bytes (537 in the XML build) |
| `0x936AFE0` | Chain cave, 10 bytes |
| `0xEBC5520` | Data, 20 bytes: fraction (0 = off), state (0 off, 1 left, 2 right), run-on in ms, deadline, announcement distance |
| `0xEBC5534` | Lock, 4 bytes |
| `0xEBC5538` | Tick counter, runs freely |

All of it can be adjusted in the running game without reloading the payload —
a second load would switch the mod off. The fraction is at `0xEBC5520`, the run-on
at `0xEBC5528`.

**The hook site runs about 500 times per second**, not once per frame — measured with the
tick counter. In the normal case the block returns after about twenty instructions, which does
not matter. The run-on no longer counts those passes but reads the game's own millisecond
counter, so a second is a second however busy the game is.

The `ncall` of the phone payload wants the same five bytes, and LeonidaLoader and
VI-Patch's loader are said to use this tick as well — the mod chains itself behind whichever
known target it finds there and leaves foreign code untouched, but **only one mod can own these
five bytes.** Remote Engine Start takes a different instruction in the same function and is
therefore no problem; see [what you should know first](#what-you-should-know-first).

The code is written first and the target of the call last — and **only the four bytes
of the rel32 behind the `E8`**, not all five. These four bytes lie at `0x707C1FC`, i.e. at
an address divisible by 4 (a `_Static_assert` guarantees that). A thread thus always sees
either the old or the new target, never a half-written instruction. **That is why
no `SIGSTOP` is needed:** the game is not stopped at all. Until 09.12.2026 all
five bytes were written and the game was stopped for it — a stopped game with 60 threads
and open GPU jobs was itself a suspect after the crashes of that day. Every
write is read back. Beforehand the payload checks that the
load address is right, that there really is a call at the call site, that the previous target is a
known one, and that the code locations are empty or contain exactly our code. If anything does not fit,
**nothing** is written.

### Signalling by hand remains possible

The mod only calls on a change: an instruction comes into range (once on), it drops away
or changes side (once off, once on). In between it does not touch the indicator, so you can
signal yourself at any time. If you get out, it only notes "off" and switches nothing.

### The fraction

The indicator must come on before the turn, and "before" has to mean the same thing whether the
game counts in metres or in feet. So the mod never compares the distance against a number. It
keeps the largest distance it has seen while an instruction is running — that is the distance at
which the navigation announced it — and switches the indicator on once the current distance has
fallen to a fraction of it. The unit cancels out.

Dividing a float by a constant would normally mean SSE, and the block deliberately uses none.
It does not need any: for positive floats the bit pattern is a piecewise linear approximation of
the logarithm, so taking a fixed amount off the bits multiplies the value by a fixed factor. The
amount for 80 percent is `0x280000`, which is simply the difference between the bits of `100.0f`
and of `80.0f` — the payload computes it that way from the percentage in the settings file, with
no maths library. Three instructions, no floating point, and exact wherever the ratio is a power
of two: 50 percent gives exactly a half.

The approximation makes the real factor wander by a few percent inside each binade. At an
announcement of 130 to 145 that is a metre or two, which is nothing next to how precisely anyone
can say where a turn "begins".

### Run-on

After the instruction drops away it keeps blinking for **one more second** — the distance drops
to `0.00` already at the junction, but the indicator should still be on during the turn.

Counting is done in **real game time**, not in ticks: the mod reads the game's millisecond
counter at `0xEB99610`. A tick counter would not be time, because the hook site runs
between 640 and 1400 times per second depending on load — the same counter value would be 0.4
seconds once and 1.6 seconds another time. When hooking, the payload reads the counter twice 300 ms apart;
if it moves but not like a clock, it **does not hook at all**, because then the indicator would
never go off again after the turn. If it stands still, the game is paused or in the
background - as it always is when the payload is started from Payload Manager on the console
itself. Since v1.2.4 the payload then waits up to two minutes for the game to run again
(notification "waiting for the game to run") and hooks as soon as it does.



The distance drops to 0 already **at the junction**, not only after the turn. Without
run-on the indicator would go off exactly there, while you are still turning in. That is why it stays on for
about two more seconds after the instruction drops away (1000 ticks, `0x9369348`). If the next instruction arrives in this
time, it simply stays on or changes side.

## Status: it runs on its own

Confirmed in the game on 09.12.2026: the indicator sets **without any further payload in the chain**.
Before, it only worked as long as the phone payload was hooked in as well.

The difference is the **atomic redirect**. Before, five bytes of the call site were replaced
and the game stopped with `SIGSTOP` meanwhile; that broke it twice. Now only the
rel32 is written — four aligned bytes, a single write access — and the `E8` stays
in place, so every thread sees either the old or the new target and nothing has to
be stopped.

**v1.2 was broken twice over, and v1.2.1 mends both.** Its payload could not install at all:
the readback check held a 512-byte buffer and the block had grown to 537, so every write was
refused before it happened ("code could not be written"). And hooked, it could never trigger:
the announcement distance and the lock had been given the same address, `0xEBC5530`, so each
pass read the lock's 1 as the announcement and compared the distance against four fifths of
itself. The lock now sits at `0xEBC5534`, the tick counter at `0xEBC5538`, and build-time
assertions keep them apart. Both were found the first time the build met a console.

## Protection against concurrent entry

On 09.12.2026 it was measured that the hook site is called by **three threads**
(stack ids `7ee9`, `7eea`, `7eeb` with 89,893, 477,529 and 6 passes in just under seven
minutes, together about 1,400 ticks per second). If two threads run through the block at once,
both see the same change and **both call the native**.

That is why the block takes a lock at the start — `lock cmpxchg` on `0xEBC5534` — and releases it at the
single exit. Whoever does not get it does nothing this pass; the next tick
comes in milliseconds. The `ncall` of the phone payload does the same at the same spot.

Two side effects you need to know: the tick counter is not incremented on skipped passes,
so under load it comes out slightly too low. And if a thread died in the middle of the block,
the lock would stay at 1 and the mod would be silent until it is hooked in again — silently, but
unlikely, because it is only held for microseconds.

## The reader: looks without touching anything

`gta6-blinker-leser.elf` is a second payload that **cannot write anything** — it includes only
`payload/gemein.h`, and there is no write function there. It answers the two questions
that are open after the crashes of 09.12.2026:

1. **What is at the hook site right now, and what does the call point to?** Lock function,
   our cave, `ncall` or foreign code — the payload names it.
2. **Is the memory the mod uses really free?** All addresses of the mod come from
   a map, not from a check. A single look is not enough for that: if there is
   a 0, the game can still occasionally use the spot. That is why the reader reads
   `0x9369340`–`0x93693FF` and `0x936A000` **twenty times, one second apart**, and
   logs every byte that moves.

The log is in `/data/gta6-blinker/leser.log`, a short version appears as a notification on the
screen. Reading goes through the kernel and does not hook into the game tick, so it cannot
kill the game.

## Measuring build: calls nothing, only counts

On 09.12.2026 GTA 6 crashed one to two minutes after installation. The cause is not proven —
there was no crash report —, but looking into it turned up a real flaw: **the indicator block has no
protection against concurrent entry.** `ncall`, which hangs at the same spot, deliberately has
one (`lock cmpxchg`). And the spot runs
about 500 times per second, i.e. about 17 times per frame — that can be one thread that runs often,
or several that overlap. If two run through the block at once, both see
the same change and **both call the native**.

Whether protection is enough or whether the call at this spot is simply too
risky depends on that. That is why there is `payload/asm/messer.S`, 107 bytes that touch **not a single
game function and no field of the game**. They only count:

| Address | Contents |
|---|---|
| `0x9369340` | Lock (only for counting), ticks in total, how often the lock was taken, how often the table was full — 4 bytes each |
| `0x9369380` | eight slots of 16 bytes: id of the thread, number of passes |

The id of a thread is the upper bits of `rsp` (without the lowest 20, i.e. in
steps of 1 MiB) — every thread has its own stack. **When reading it off, note:**
if a stack lies just at a MiB boundary, a single thread can occupy two slots
whose ids differ by exactly 1. Several slots are therefore only several
threads if the ids lie far apart.

Switch it on, on the console:

```sh
mkdir -p /data/gta6-blinker && touch /data/gta6-blinker/measure
```

Then load the payload — it installs the measuring build instead of the indicator and reports
"Measuring block on". Drive for a while, then **load once more**: the payload writes the
counters to the log `/data/gta6-blinker/blinker.log`, reports them briefly on the screen and
unhooks the measuring build again. So you need nothing that reads game memory for this.
Back to the indicator: delete the file `measure`.

Which build is unhooked is decided by **the memory**, not by the switch file: the
payload compares what is at the code location and acts accordingly.

## Reuse it — gladly

**Build this in wherever you like.** Into your own trainer, a mod menu, a bigger
mod collection, rewritten or in pieces. The addresses, the path to the vehicle, the
argument order of the native and the way of redirecting the call atomically are explicitly here
to be copied — finding them out was the work, not the copying.

**A mention would be nice.** No obligation, no form, one line in the readme or in the
credits is enough. A pointer back to this project helps the next person who is looking for the same spot
in the game.

So that this also holds legally and is not only meant kindly, the part you
actually build in is under **MIT**:

| Part | License | What it means |
|---|---|---|
| [`payload/asm/blinker.S`](payload/asm/blinker.S), [`payload/asm/messer.S`](payload/asm/messer.S) | **MIT** | The actual mod. Depends on no foreign header. Put it in a closed trainer, a mod menu, whatever you want |
| The findings: addresses, field meanings, argument order, the atomic redirect | **free** | Facts cannot be licensed. Use them without having to heed anything here |
| `payload/main.c`, `payload/leser.c`, `payload/gemein.h` | **GPL-3.0-or-later** | The loader payload. It includes `<ps5/kernel.h>` from the ps5-payload-dev SDK, which is itself under GPL-3 — there is no other way. Whoever copies this part inherits the GPL. Whoever takes only the block or the knowledge does not |

## What is still missing

**Who sets the block.** The block on the indicators was seen to come back by itself within two
seconds of being cleared, set by something the game calls source 3; the indicator stalk fits,
nobody has measured it. Nor whether signalling by hand still behaves as before in a car the mod
has unblocked. `gta6-blinker-hebel.elf` is made for exactly this: it reads only, and for 90
seconds logs every change of the two indicators of the car you sit in - on, blocked, and who
switched last - to `/data/gta6-blinker/hebel.log`. Use the stalk while it runs.

**The two light numbers, in the XML patch.** The mod clears two bits of the game's mask, one per
indicator, and which two is the game's numbering: 14 (right) and 15 (left) on 08.12. and on
10.12.2026. Since v1.2.3 the payload no longer relies on that - it looks both
numbers up in the running game when it installs, logs them ("Light numbers: ...") and adapts
its instruction if they differ. The XML patch cannot look anything up and carries 14 and 15.

**The XML patch has not run on a console.** The payload has, on 09.12.2026: installed and
removed at the current addresses, the fraction measured over ten turns (0.75 to 0.82 of the
announcement), and the indicator seen on screen coming on by itself and going off again. The
XML build is the same block with the two values fixed, but nobody has loaded it. The run-on
ends; that it lasts exactly one second is not measured.

What has been done for the XML build without a console, on 10.12.2026: its block was
disassembled next to the payload's - the same instructions, the same four calls and 26 jumps,
the two loads replaced by `0x280000` (80 percent) and `0x3E8` (one second). And the file was
read against the source of ps-patch-system: `Patch` / `Metadata` / `PatchList` / `Line`,
`Type="bytes"`, an address taken as image base `0x400000` plus offset, a value of plain hex
digits, the file named after the title id in `xml_prospero`, `AppElf` compared with the name
of the running executable, and `AppVer` with the version the console reports for the title.
That is what the file is. Whether the loader runs on your firmware and with your other
payloads is its business, and not something this project has tried.

**The block has 3 bytes left.** 541 of the 544 bytes between "Gyro aim" and "Dismemberment" in
the shared map are used. Anything bigger needs its own memory from `mmap`, the way VI-Patch
does it for payload mods — which the XML path cannot have.

**Own memory instead of the shared rest.** The indicator sits in the free end of the
code segment, and there every byte is assigned several times over (see above). VI-Patch does it right for
its pure payload mods: a short one-time code calls `mmap` **in the game** and gets
its own RWX block (for it 256 KB from RVA `0xE800000`) that belongs to nobody. Exactly that
is what this mod would need too, then it would be compatible with everything.

## Thanks

- [GTA6-Remote-Engine-Start](https://github.com/Diner0l/GTA6-Remote-Engine-Start) by Diner0l:
  that is where the millisecond counter `0xEB99610` was found, with which the run-on is now a real
  second instead of an estimated one. It also has the pad state (`0xE463660`) and the note
  that the game's lock is **recursive** — which explains why natives can be called
  at this spot at all.
- [VI-Patch](https://github.com/ZiZc3/VI-Patch) by ZiZc3 and contributors: the shared
  memory map `src/caves.map`, which shows who owns the bytes in which this mod
  sits.



Split in two, for a technical reason:

- **MIT** for `payload/asm/blinker.S` and `payload/asm/messer.S` — see [LICENSE.MIT](LICENSE.MIT).
- **GPL-3.0-or-later** for the rest of the payload — see [LICENSE](LICENSE). It includes
  `<ps5/kernel.h>` from the [ps5-payload-dev SDK](https://github.com/ps5-payload-dev/sdk),
  which is under GPL-3 and gives no linking exception. This license is therefore not chosen,
  but inherited.
