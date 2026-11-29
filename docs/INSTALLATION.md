# Installing FFBE PSP

This guide is for playing. To build the data from scratch, see [BUILDING.md](BUILDING.md).

## 1. What you need

- A **PSP-2000, PSP-3000 or PSP Go** with custom firmware. Recommended: **ARK-4** (the newest). PRO or LME also
  work. The PSP-1000 (the "fat" one) has 32 MB and the game doesn't fit.
- A **Memory Stick of 16 GB or more**, formatted as FAT32 (the PSP does it in *Settings → System Settings →
  Format Memory Stick*).
- Or **PPSSPP** on PC or Android.
- The **EBOOT.PBP** from this repository's *Releases* page.
- The **FFBEBATTLE** folder with the game data, built on a PC with `tools/build_all.py` and your copy of
  exvius-offline ([BUILDING.md](BUILDING.md)). This repository does not distribute the game data.

## 2. Put the folder together

After running `build_all.py` you have an `FFBEBATTLE` folder with all of this (among other things):

```
FFBEBATTLE/
  battle.dat, missions.dat, story.dat, library.dat, tutorials.dat … (tables)
  bgm/  maps/  movies/  units_lo/  monsters/  espers/  ui/  fonts/  tuto/  library/ …
  fx/                     (optional, ~6 GB: ability effects)
```

Copy the contents of the Release zip on top of it (the `EBOOT.PBP` and `ui/font.uif` go inside `FFBEBATTLE`).

## 3. Copy it to the PSP

Connect the PSP over USB (*USB Connection* in the XMB) or put the Memory Stick in a card reader.

```
ms0:/PSP/GAME/FFBEBATTLE/      ← the whole FFBEBATTLE folder, WITHOUT fx/
ms0:/FFBEPSP/fx/               ← the fx/ folder (optional)
```

- `fx/` can also go inside `FFBEBATTLE/`; the game looks for it in both places. Keeping it apart just makes it
  easier to copy and update the rest.
- On the **PSP Go** the internal storage is `ef0:` instead of `ms0:`.
- Copying ~10 GB over USB takes a while; a card reader is much faster.

Open the game from *Game → Memory Stick → FFBE PSP*.

## 4. PPSSPP

- Copy `FFBEBATTLE` to the `PSP/GAME/` folder of PPSSPP's memory stick (on Windows it's usually
  `Documents/PPSSPP/PSP/GAME/`; on Android, `PSP/GAME/` inside the folder you chose) and open it from *Games*.
- Recommended settings: *Graphics → Backend* Vulkan or OpenGL, 2× internal resolution or more; *System →
  Fast memory* enabled.

## 5. PSP settings

- **CPU speed**: the game asks for 333 MHz at startup. If you forced a different speed for homebrew in the ARK
  menu, set it to *Default* or 333/166. Don't overclock beyond that: if the PSP turns off by itself a few seconds
  after starting the game, the first thing to check is the CPU speed and the battery.
- Disable plugins the first time you try it (display, cheats, automatic overclock).
- In-game *Options*: *Background Effects* and *Battle Effects* set to OFF make it smoother.

## 6. Updating to a new version

1. Back up `save.dat` (and `slot1.dat`… if you use slots), which are in `ms0:/PSP/GAME/FFBEBATTLE/`.
2. Replace the `EBOOT.PBP` and the files listed in the Release notes.
3. Your save stays where it is.

## 7. If something goes wrong

| What happens | What to do |
|---|---|
| Error 80010002 or similar when opening it | Check that the path is exactly `ms0:/PSP/GAME/FFBEBATTLE/EBOOT.PBP`. On a real PSP the game runs as homebrew (not as an ISO). |
| The PSP turns off a few seconds after starting | Set the CPU speed to *Default* or 333/166 in the ARK menu, disable plugins and charge the battery. If it keeps happening, use the diagnostic EBOOT from the Release (`diagnostico/EBOOT.PBP`): it writes `log.txt` step by step; send it in an Issue. |
| It closes at startup, or text, icons or music are missing | Part of the folder is missing: copy the whole `FFBEBATTLE` again. |
| *Guides* or *Help* are empty | `library.dat` + `library/` or `tutorials.dat` + `tuto/` are missing. |
| A screen doesn't load or gets stuck | Hold **L + R + SELECT** there, take a photo of the numbers at the top and send `log.txt` (from the game folder) in an Issue. |
| The sound crackles | Close plugins and check that the CPU isn't forced below 333 MHz. |
| Corrupted save | The game keeps the previous one in `save.bak`: you can load it in *Options → Save Data → Backup*. |

To report: *Issues → New issue → Bug report*.
