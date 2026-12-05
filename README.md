# cinem

Custom firmware for the **Canon EOS M** (Canon firmware 2.0.2), built for one thing: **10-bit RAW video, 2.5K (2520 x 1080), 1:1 sensor readout**, with a minimal interface.

It is a heavily reduced fork of [Magic Lantern](https://www.magiclantern.fm/) (crop_mood / crop_rec_4k_mlv_snd branch). Canon's own interface is switched off once LiveView runs, Magic Lantern's menu is never started, and what is left is a short custom UI.

> **Unofficial, experimental, use at your own risk.** Not affiliated with Canon or with the Magic Lantern project. It runs on one camera body so far. It only works on the EOS M with firmware 2.0.2: addresses and button codes are hard-coded for that model.

Documentation complète en français : [docs/LISEZMOI.md](docs/LISEZMOI.md).

## What it does

- Boots to a logo, then a clean LiveView with two bars (resolution, frame rate, card space / shutter, aperture, ISO, white balance).
- Direct controls: wheel = shutter, UP/DOWN = ISO, SET/LEFT = white balance, INFO = focus magnifier, MENU = settings, RECORD = start/stop.
- In the magnifier, with an autofocus lens: UP/DOWN and SET/LEFT drive the focus motor (medium and fine steps).
- While recording: black screen with a counter and the file name. Only RECORD is active.
- Menu: resolution, focus peaking (colour, amount), RAW overexposure zebras, SD overclock, screen sleep, date and time.
- Recording is MLV (lossless compressed), written by Magic Lantern's `mlv_lite`.

## Install

Plug in the SD card (formatted in the camera, named `EOS_DIGITAL`), then on macOS or Linux:

```
curl -fsSL https://raw.githubusercontent.com/dumanhaydar/cinem/main/get.sh | bash
```

It downloads the latest published build, checks its SHA-256, shows the card it found and asks before writing. To read the script first: open [get.sh](get.sh).

### A card with another name, and options

If the card is not named `EOS_DIGITAL`, add `-s --` after `bash`, then the volume path. `-s --` tells bash that what follows is for the script:

```
curl -fsSL https://raw.githubusercontent.com/dumanhaydar/cinem/main/get.sh | bash -s -- /Volumes/MY_CARD
```

Quote a name with spaces: `bash -s -- "/Volumes/My Card"`. To find the exact volume name: `ls /Volumes` (macOS), `lsblk -o NAME,LABEL,MOUNTPOINT` (Linux).

Options go in the same place and can be combined:

| Option | Effect |
|---|---|
| `/Volumes/XXX` | use this volume instead of looking for `EOS_DIGITAL` |
| `--yes` | do not ask for confirmation |
| `--no-eject` | do not eject the card at the end |
| `--force` | accept a volume larger than 256 GB |

A specific version instead of the latest: `... | CINEM_VERSION=v2026.12.05 bash` (needs a GitHub Release with that tag).

With a path given by hand, the script no longer checks the volume name: it only checks that the folder is writable and under 256 GB, then shows the path and size and asks for confirmation. Read what it shows.

A card with a different name was usually formatted on the computer. Installation works, but the camera prefers a card it formatted itself: formatted in the body, it is named `EOS_DIGITAL` and the short command is enough.

### Manual install

Download `cinem.zip` (from the `release` branch, or built with `tools/make_release.sh`), unzip it, then:

| System | How |
|---|---|
| macOS | double-click `install.command`, or run `./install.sh` in a terminal |
| Linux | `./install.sh` |
| Windows | `powershell -ExecutionPolicy Bypass -File install.ps1` (not tested yet) |

The script backs up any previous `autoexec.bin` to `CINEM_BACKUP/`, copies the firmware and fonts, verifies the copy and ejects the card. It never formats and never touches your clips or settings.

### How the script picks the card

- With a path (`./install.sh /Volumes/MY_CARD`): it uses that one.
- Without a path: it looks for a mounted volume whose name starts with `EOS_DIGITAL`, the name the camera gives a card when formatting it. It searches `/Volumes` (macOS), then `/media/<user>`, `/run/media/<user>`, `/media` and `/mnt` (Linux). On Windows it uses the volume label.
- Exactly one card found: it offers it. None: it stops. Several: it lists them and stops, you have to name one.
- Before writing, it shows the card and its size and asks for confirmation (`--yes` to skip).

Safeguards: it refuses `/`, your home folder, and any volume larger than 256 GB (unless `--force`). It never deletes or formats anything: it writes `autoexec.bin`, the fonts in `ML/fonts/`, and `ML-SETUP.FIR` if missing.

Limits: a card that was renamed or formatted on the computer is not found, give its path. The card is recognised by name and size, not by type: another disk named `EOS_DIGITAL` under 256 GB would be offered. Hence the confirmation.

**First time on a camera or card:** with the mode dial on photo, run *Firmware update* once from the Canon menu. This runs Magic Lantern's installer (`ML-SETUP.FIR`), which makes the camera and the card bootable. Then switch the dial to video.

To go back to stock: delete `autoexec.bin` from the card, or format the card in the camera.

## Known issues

- With an autofocus lens, Canon's own screen flashes briefly when a setting is changed. Cosmetic, being worked on.
- Tested on a single camera body.

## Build

Needs `arm-none-eabi-gcc`.

```
cd platform/EOSM.202
make SHELL=/bin/bash INSTALL_ALL_SCRIPTS=true autoexec.bin
cd ../.. && tools/make_release.sh
```

`make clean` also deletes files tracked by git; restore them with `git checkout -- platform/EOSM.202`.

## Other cameras

Not supported. The Magic Lantern base is portable, but the custom parts are not: the button hook, the Canon RAM/ROM addresses, the button codes, the clock-setting routine and the sensor mode are specific to the EOS M 2.0.2. A port to a close relative (650D, 700D, 100D, EOS M2) is plausible but each address has to be found and tested on the real body.

## Licence

GPL v2 or later, like Magic Lantern, which this is derived from. See [COPYING](COPYING). No Canon code or ROM dump is included.
