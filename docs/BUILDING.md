# Building FFBE PSP from scratch (for players and beta testers)

The project **does not distribute anything from Square Enix**: no sprites, no music, no game data. Everyone
converts their own copy of the data in the exvius-offline repo. This document explains how, and which parts are
already automated.

## What you need

- A PC with Python 3.10+ (with `Pillow` and `numpy`), `curl` and `ffmpeg`, and about 30 GB free for the work.
- The PSP toolchain (`pspdev`) to build the EBOOT, or the prebuilt EBOOT (the code can be distributed).
- A PSP-2000 / 3000 / Go with custom firmware (ARK-4 or PRO/LME) and a 16 GB or larger memory card
  (with the data compressed the game takes about 3.5 GB, plus 6 GB of optional battle effects), or PPSSPP.

## Steps

```
git clone https://github.com/Elvlin/exvius-offline REPO
python3 tools/build_all.py REPO FFBEBATTLE
```

You also need `git` (the sprites stage fetches, with a partial clone, the Global event monsters that aren't in
the repo's .cpk files from the public dump DaddyRaegen/ffbe_asset_dump).

`build_all.py` downloads only the files it needs from the repo (with HTTP ranges, via `tools/repo_fetch.py`; you
don't have to download the ~18 GB of packages) and runs the tools in order. At the end, copy the Release files
(`EBOOT.PBP` and `ui/font.uif`) or your own build into `FFBEBATTLE`; how to put it on the PSP or PPSSPP is in
[INSTALLATION.md](INSTALLATION.md).

## If the build fails

- **Run the same command again.** Every stage reuses what it already downloaded, so it picks up where it stopped.
  To repeat only one stage: `--etapas sprites` (stages: indice, mst, datos, sprites, batalla, mapas, sonido,
  interfaz, videos).
- On Windows use `python` instead of `python3`, and install Git for Windows, curl (included in Windows 10/11) and
  ffmpeg, all reachable from the PATH. The script checks all this before starting and tells you what's missing.
- `git checkout ... returned non-zero exit status 255` in the sprites stage (Windows): fixed on Nov 29, 2026.
  Update `tools/` (download the repo again or `git pull`) and run the same command: it now retries, downloads in
  small batches and, if some event monster still won't download, carries on without it.
- `[WinError 32] The process cannot access the file` in the sonido stage, or `FileNotFoundError: [WinError 2]`
  in the videos stage (Windows): fixed on Dec 1, 2026. Update `tools/` and run only those two stages:
  `python ffbe-psp-en\tools\build_all.py exvius-offline FFBEBATTLE --etapas sonido,videos`.
- Since Dec 1, 2026 the script remembers which stages finished (`_trabajo/etapas_hechas.json`): running the same
  command again skips them and starts at the one that failed. `--todo` redoes everything.
- To save the whole output to a file for an Issue (PowerShell):
  `python ffbe-psp-en\tools\build_all.py exvius-offline FFBEBATTLE 2>&1 | Tee-Object -FilePath build_log.txt`
- `error: unable to read sha1 file of monster_animated/...` in the sprites stage (Windows): fixed on Nov 30,
  2026. The event monsters are now downloaded directly over HTTP. Update `tools/` and run the same command.
- `json.decoder.JSONDecodeError: Extra data: line 1 column 8` in the batalla stage: fixed on Nov 30, 2026
  (exvius-offline v0.1.93 changed the header of its .tsv tables). Update `tools/` and run the same command.
- Use the latest tools from the repository (`git pull` or *Code → Download ZIP*), not the "Source code" zip of a
  Release: that one is frozen at the release date and doesn't get these fixes.
- When you open an Issue, attach the full console output.

## Automated stages

| Stage | What it does | Status |
|---|---|---|
| indice | reads the directory of the repo's 23 packages | ✅ |
| mst | downloads `static/mst_decoded` and `static/text_decoded` | ✅ |
| datos | rank, recipes, quests, morale, unitup, spchal, itemcap, login, expedition, vcards, exchange, gates, modes, challenges, gacha (+ box, select, gachafx), tfa, library (+ library/ with the gallery backgrounds) | ✅ (checked: byte-for-byte identical to the tested ones) |
| batalla | battle.dat, passives.dat, items.dat, ai.dat, fields.dat, bgids.dat, music.dat, missions.dat, scripts.dat, espers (espers.dat, compressed espers.pak and thumbnails) | ✅ (needs the converted monsters in `FFBEBATTLE/monsters` first) |
| sprites | units (`units_lo`), monsters (+ the Global event ones from the public dump, with `git`), backgrounds (`bgs`), Vision Cards (`vcards`), already compressed | ✅ (downloads ~2.5 GB of .cpk) |
| mapas | towns (with their events), field characters, explorations, scenes, world maps, Vortex banners, World of Visions maps, map effects, all compressed (`tools/build_mapas.py`, resumable with `--desde`) | ✅ (downloads ~4 GB) |
| sonido | music (`bgm`), sound effects (`maps/se` + `vol.dat`), battle sounds (`battlese.dat`) | ✅ (ffmpeg; downloads ~1.3 GB) |
| interfaz | UI pieces (`ui/ui.fmp`), font (`ui/font.uif`, M PLUS Rounded 1c downloaded from google/fonts), icons, unit icons, number fonts (`fonts/`), battle banners (`maps/fx/battle_animation__*`), Help tutorials (`tutorials.dat` + `tuto/`, `build_tutorials.py`) | ✅ |
| efectos | baked BISHAMON effects (`fx/`; ~13 h and 6 GB, optional) | pending |
| videos | summon videos (`espers/movies`), story videos (`movies`: `build_story_movies.py`) and Limit Burst videos + `lbmovies.dat` (`build_lb_movies.py`) | ✅ (ffmpeg) |

While a stage is pending, each tool in `tools/` has its own "Uso:" (usage) in its header.

## Before releasing a beta

1. ~~Automate the stages~~ ✅: `build_all.py` builds everything except the BISHAMON battle effects (`fx/`, optional).
2. ~~Test on a real PSP~~ ✅: runs on a PSP-3000 with ARK-4 as homebrew; sound, memory and loading were tuned
   with what was seen there.
3. Play a new game from the tutorial to the end of chapter 1 without test cheats.
4. ~~Back up the save before writing it~~ ✅: the game writes `save.new` and, if it came out whole, keeps the
   previous save as `save.bak`; if `save.dat` is missing or damaged, it loads `save.new` or `save.bak`.
5. ~~Publish the code on GitHub~~ ✅: README, [INSTALLATION.md](INSTALLATION.md), Issue templates (bug report and
   feedback) and the EBOOT in Releases.

## Compressing the data and building the ISO

> On a real PSP the game runs as **homebrew** (a folder in `PSP/GAME/`), not as an ISO: ARK-4 doesn't give ISOs
> the large memory and the PSP-3000 showed error 80010002. The ISO is for PPSSPP only. The compression is used in
> both forms (`build_all.py` already does it).

Forced by the PSP: the Memory Stick is FAT32 (no file over 4 GB) and reads slowly, so maps and sprite packages are
compressed (zlib; the game decompresses them when reading):

```
python3 tools/fmp_link.py zip FFBEBATTLE/maps/*.fmp FFBEBATTLE/maps/*/*.fmp        # maps: 2 GB → 0.6 GB
python3 tools/fmp_link.py zippak FFBEBATTLE/units_lo/*.pak FFBEBATTLE/monsters/*.pak \
        FFBEBATTLE/bgs/*.pak FFBEBATTLE/vcards/*.pak FFBEBATTLE/espers/espers.pak   # 3.5 GB → 0.5 GB
python3 tools/build_iso.py FFBEBATTLE FFBE_PSP.iso --extra FFBEPSP              # 2.4 GB ISO
```

- `FFBE_PSP.iso` opens in PPSSPP. It holds the EBOOT, all the data and every folder except `fx/` (6 GB of battle
  effects, which don't fit with the rest in 4 GB).
- The `FFBEPSP` folder (with `fx/` inside) goes in the **root** of the memory: `ms0:/FFBEPSP/`. The save
  (`save.dat`) is also kept there, because the ISO can't be written.
- `build_iso.py --segundos N` stops after N seconds and continues where it left off when run again (useful on slow
  machines); the result is byte-for-byte the same.

## Data that isn't in Elvlin's repo

The sprites of 383 Global event monsters (used by the rebuilt quests) come from the public dump
[DaddyRaegen/ffbe_asset_dump](https://github.com/DaddyRaegen/ffbe_asset_dump):

```
git clone --filter=blob:none --no-checkout https://github.com/DaddyRaegen/ffbe_asset_dump DUMP
cd DUMP && git checkout HEAD -- monster_animated monster_animated_csv     # or only the missing ids
python3 tools/convert_units.py DUMP out_monsters2 --kind monster --scale 0.75
python3 tools/pack_units.py out_monsters2 FFBEBATTLE/monsters --max-mb 23 --name monsters2
python3 tools/fmp_link.py zippak FFBEBATTLE/monsters/monsters2_*.pak
```

Then run the `batalla` stage of `build_all.py` again (event quests only get in if their monsters have a sprite).
The banner art: `python3 tools/build_gacha_art.py REPO MST TEXTS index.json FFBEBATTLE`.
