# FFBE PSP

**Final Fantasy Brave Exvius for the PSP**: a fan-made *demake* of the offline version of the game
([Elvlin/exvius-offline](https://github.com/Elvlin/exvius-offline)), as faithful to the original as possible, for
the PSP-2000 / 3000 / Go with custom firmware and for PPSSPP.

> **Versión en español:** [raulhernandezca22-sketch/ffbe-psp](https://github.com/raulhernandezca22-sketch/ffbe-psp).
> This repository holds **code and tools only**: you build the game data from your own copy of exvius-offline
> with `tools/build_all.py` (see [docs/BUILDING.md](docs/BUILDING.md)). Bug reports and feedback are welcome in
> *Issues*.

**Status:** beta (November 2026). Runs on PPSSPP and on a real PSP-3000 with ARK-4.

---

## What's in it

- **The full story**: worlds, regions, dungeons and quests with their real waves, story scenes, towns with their
  events, explorations and the story videos.
- **Turn-based battles** like the original's: chains, Limit Bursts (with their videos), espers and summons (with
  their videos), breaks, status effects, monster AI, boss scripts, AUTO and Auto Limit Burst.
- **Units**: equipment, materia, enhancement, awakening, conversion, selling, trust (TMR/STMR), Vision Cards.
- **Summons** (the repo's banners), shops, exchange shops, crafting, expeditions, the Dimensional Vortex, Clash of
  Wills, side quests, challenges, daily rewards, mailbox.
- **Guides** (the game's Library), **Help** (the original's 64 picture tutorials) and a "what's next" guide for
  the story.
- **Options** like the original's (sound, dialogue Auto / Skip, exploration and battle effects…) and
  **Save Data** with 3 slots, the previous save and a new game.

Whatever depended on the touch screen or on the server in the original is mapped to the PSP buttons or left out
(see [Limitations](#limitations)).

## What you need

| | |
|---|---|
| Console | PSP-2000, 3000 or Go with custom firmware (**ARK-4** recommended; PRO / LME also work). The PSP-1000 doesn't have enough memory. Or a recent **PPSSPP** on PC or Android (tested with 1.20). |
| Storage | A Memory Stick of **16 GB or more** (FAT32). The data takes ~3.5 GB, plus an optional ~6 GB of battle effects. |
| PC | To build the data: Python 3.10+ with Pillow and numpy, `git`, `curl`, `ffmpeg` and ~30 GB free. |

## Quick install

1. Download `EBOOT.PBP` from the [Releases](../../releases) page.
2. Build the game data on your PC from your copy of exvius-offline (once; it takes a few hours). Always use the
   **latest tools** from this repository (`git clone` or *Code → Download ZIP*), not the "Source code" zip of a
   Release: that one is frozen and doesn't get the build fixes. On Windows type `python` instead of `python3`.
   ```
   git clone https://github.com/raulhernandezca22-sketch/ffbe-psp-en
   git clone https://github.com/Elvlin/exvius-offline
   python3 ffbe-psp-en/tools/build_all.py exvius-offline FFBEBATTLE
   ```
   If it stops, run the same command again: it continues where it left off. Before that, update the tools
   (`git -C ffbe-psp-en pull`).
3. Copy to the Memory Stick:
   ```
   ms0:/PSP/GAME/FFBEBATTLE/EBOOT.PBP
   ms0:/PSP/GAME/FFBEBATTLE/...        (everything build_all.py produced, except fx/)
   ms0:/FFBEPSP/fx/                    (optional: the battle effects)
   ```
4. On the PSP: Game → Memory Stick → **FFBE PSP**.

The full guide, with PPSSPP, the PSP Go and what to do if something fails, is in
[docs/INSTALLATION.md](docs/INSTALLATION.md).

## Recommendations

- An up-to-date **ARK-4**. The game already asks for a 333 MHz CPU at startup; if your CFW forces a speed for
  homebrew, set it to *Default* or 333/166. Don't overclock beyond that.
- No display or cheat plugins enabled the first time you try it.
- A fast Memory Stick (or a good-brand microSD adapter) shortens loading.
- For smoother play: *Options → Exploration Options → Background Effects* and
  *Battle Effect Options → Battle Effects* set to OFF.
- On PPSSPP: Vulkan or OpenGL backend, 2× internal resolution or more, and *Fast memory* enabled.

## Controls

| Where | Buttons |
|---|---|
| Menus | D-pad or stick: move (hold to repeat) · ✕ confirm · ○ back · L / R change page or tab |
| Battle | ↑↓ choose unit · ✕ attack (or use its readied ability) · ○ defend · △ abilities (✕ use now, □ ready it) · L items · □ Limit Burst · R chain: every unit that hasn't acted goes, staggered, each with its readied ability or a normal attack · ←→ target · START end turn · SELECT AUTO · L + SELECT flee |
| Maps | D-pad or stick: walk · ✕ talk / examine · in explorations L + R + START: give up |
| Scenes | ✕ next message · START skip the scene (if *Skip* is ON) |
| Tutorials | ←→ page · ↑↓ scroll · ✕ next · ○ close |
| Diagnostics | L + R + SELECT: memory in use (for bug reports) |

## Limitations

- The screen is 480 × 272 and landscape: the original's (portrait) screens are rearranged, and what you did by
  touch you do with buttons. The game's own tutorials show the phone gestures.
- No online play: no friends, arena, online raids or purchases; lapis come from rewards and challenges.
- 7 Limit Burst videos are missing because the exvius-offline repo doesn't include them (5 Japan-only and 2
  collaborations).
- The battle effects (`fx/`) are optional and take ~13 hours to bake; without them the game works the same, only
  without the ability animations.
- The PSP has 64 MB of memory and a slow Memory Stick: the first load of each screen takes a moment.

Everything changed because of the PSP is marked "Forzado por la PSP" ("forced by the PSP") in the code and in
[docs/ANALISIS.md](docs/ANALISIS.md).

## Bug reports and feedback

Open an *Issue* with the **Bug report** or **Feedback / suggestion** template. For a bug, these help a lot:

- PSP model and CFW (or PPSSPP version).
- Which screen or quest, and what you did before.
- A photo or screenshot.
- The numbers shown at the top with **L + R + SELECT** on that screen.
- `log.txt` and `save.dat` from the game folder (`ms0:/PSP/GAME/FFBEBATTLE/`).

## For developers

```
psp/battle/   the game (C, pspdev): make → EBOOT.PBP
psp/src/      the engine (battle, maps, menus, video, sound…)
tools/        converters and build_all.py (Python)
docs/         BUILDING.md, INSTALLATION.md (English); ANALISIS.md (how the original works and what was done)
              and DESARROLLO.md (development log), in Spanish
tests/        tests for the converters
```

The code comments, the analysis and the development log are in Spanish.

Build the EBOOT with Docker: `docker run --rm -v "${PWD}/psp:/src" -w /src/battle pspdev/pspdev make`.

## Notice

A non-profit fan project with no relation to Square Enix or gumi. *Final Fantasy* and *Final Fantasy Brave
Exvius* are trademarks of Square Enix. This repository does **not** include anything from the game (sprites,
music, videos, text or data): everyone converts them from their own copy. Don't upload converted data to this
repository or to the Issues.

The text font is [M PLUS Rounded 1c](https://github.com/google/fonts/tree/main/ofl/mplusrounded1c) (SIL Open Font
License), chosen because it looks like the game's and reads well on the PSP.

Thanks to [Elvlin/exvius-offline](https://github.com/Elvlin/exvius-offline),
[DaddyRaegen/ffbe_asset_dump](https://github.com/DaddyRaegen/ffbe_asset_dump) and the
[pspdev](https://github.com/pspdev) team.

## Support the author

This project is free and always will be. If you like my work in general and want to help me keep creating, you
can support me at [ko-fi.com/cabraman](https://ko-fi.com/cabraman). It's a personal, voluntary tip: not a payment
for this project, and it doesn't unlock anything.
