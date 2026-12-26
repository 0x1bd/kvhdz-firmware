# kvhdz-firmware

Custom firmware for the HDZero BoxPro. Based on the official
[HDZero goggle firmware](https://github.com/hd-zero/hdzero-goggle) 9.6.0-rc1.

https://github.com/user-attachments/assets/2fcc1c2e-ac1f-4b81-8dd3-6e4c7f466465

Only tested on a normal BoxPro. Never tried it on a BoxPro+, and there is no menu for Wi-Fi.

**Goggle 1 and 2 support is experimental.** The Goggle 1 files have never been tested on real goggles.
Their files have `EXPERIMENTAL` in the name.

**[Download the latest version](https://github.com/0x1bd/kvhdz-firmware/releases/latest)** and see [how to install it](#install).

**This is unofficial, flash it at your own risk.** Keep an official firmware file around so you can go back.

## Features

### Analog

- Less rolling when the signal gets bad
- Filters: `Normal`, `Soft`, `Sharp`, `Range` and `Stock` (not on Goggle 1)
- Brightness, contrast and saturation are saved separately from HDZero
- Better channel picker while flying: select the band, then the channel

`Range` tries to hold on to a bad picture the longest. It doesn't give you more actual range.

![Channel picker](docs/images/channel-picker.png)

### Menu

- Completely new menu
- Shows which channels are in use
- Video list with previews. You can play, mark and delete recordings
- ELRS backpack: bind it, start its Wi-Fi or send the channel to your VTX (not on the normal BoxPro)
- Short messages on screen, like `Recording started` or `SD card full`
- Channel, voltage, recording time and signal at the top while flying, without a background
- The battery warning gets stronger the emptier the battery is
- Own start screen with a loading bar, and faster start times

You can pick what the goggle OSD shows, move it and change its size in `OSD` > `Goggle OSD`. Press the dial while flying to hide it. Warnings still show.

### Fixes

- Full batteries no longer get the wrong cell count
- Firmware files are checked before flashing, and the chips are checked afterwards
- Updates that worked no longer show `FAILED`
- Settings survive losing power while saving
- The SD card is never repaired or formatted while something is still using it

## Controls

| Input | What it does |
| --- | --- |
| Turn the dial | Select |
| Press the dial | Open / change |
| Hold the dial | Back, or fly from the top of the menu |
| Right button | The same as holding the dial |

Don't want it to scan at every start? Set `System` > `At start` to `Menu` or `Live video`.

Every list also ends with `Back`. If holding the dial should always start flying, set `Goggles` > `Buttons` > `Hold in menu` to `Fly`.

Lists open where you left them. You can disable this under `System` > `Remember place`.

### If the goggles don't start

Turn the dial or press the button on the start screen to see the kernel logs. If it's still stuck after 30 seconds, the log gets saved to the SD card as `start-log.txt`.

### Signal meter

The signal meter can be adjusted to your analog setup in `System` > `Signal meter`. It tells you what to do before each step and measures on the analog channel you're on.

1. Turn your drone off and select `Drone off`.
2. Turn it on, keep it close and select `Drone on`.

## Install

1. Download the file for your goggles from the
   [latest release](https://github.com/0x1bd/kvhdz-firmware/releases/latest) and copy it to your SD card. Don't rename it.

   | Goggles | File |
   | --- | --- |
   | BoxPro | `HDZERO_BOXPRO-kvxd-….bin` |
   | Goggle 1 | `HDZERO_GOGGLE-EXPERIMENTAL-kvxd-….bin` |
   | Goggle 2 | `HDZERO_GOGGLE2-EXPERIMENTAL-kvxd-….bin` |

   Only copy the file for your goggles. The official Goggle 1 firmware also lists Goggle 2 files.
2. Use a **charged** battery. Don't lose power while it's flashing.
3. Go to `System` > `Firmware` > `Update` and select the file. On the official firmware it's `Firmware` > `Update Goggle`.
4. Wait for "Update complete", then turn the goggles off and on again.

> [!IMPORTANT]
> Coming from Ripples 2.0.0 or newer? It only installs its own updates, so go back to Ripples 1.2.3 first.
> This resets your settings.
>
> On a normal BoxPro, use `Firmware` > `Browse Releases` > `Offline update request` with an SD card in, and select the
> file it saves on the [Ripples releases page](https://lvty.ai/ripples/releases/) under 1.2.3. Copy the file you get
> back to the SD card and install it with `Updates on SD card`.
>
> With Wi-Fi you can pick 1.2.3 directly in `Browse Releases`, but leave the SD card in.

> [!NOTE]
> The menu can be laggy for a second on the first start after an update. It should be smooth on the next start.

To go back, install an official firmware for your goggles the same way.

> [!NOTE]
> The start screen puts one small file into the goggles' file system, `/etc/init.d/rc.log`. This file stays behind if you switch to another firmware, but shouldn't affect anything.

### It says "Chip failed" or "Update failed"

Leave the goggles on and run the update again.

### The screen stays black

This only works if the goggles still start up.

1. Unpack the `.bin` file, it's just a tar archive.
2. Copy the two chip files to the root of the SD card. They have to be named `HDZBOXPRO_RX.bin` and
   `HDZBOXPRO_VA.bin`, or `HDZGOGGLE_RX.bin` and `HDZGOGGLE_VA.bin` on Goggle 1 and 2.
3. Turn the goggles on with the card inserted and wait a few minutes.

The files are deleted from the card when it's done.

## Build

Needs Linux, CMake and Make.

```sh
git clone https://github.com/0x1bd/kvhdz-firmware.git
cd kvhdz-firmware
./setup.sh
make -C build_boxpro clean all -j$(nproc)
```

`setup.sh` can download the toolchain for you. It also deletes existing `build_*` directories.

The firmware is in `build_boxpro/out/`. For the other goggles use `build_goggle` or `build_goggle2`.

### Emulator

Runs the menu on your PC. Needs a compiler, CMake and SDL2.

```sh
cmake . -Bbuild_emu -DEMULATOR_BUILD=ON -DCMAKE_BUILD_TYPE=Debug -DHDZ_BOXPRO=ON
make -C build_emu -j$(nproc)
cd build_emu && ./HDZGOGGLE
```

| Key | Goggles |
| --- | --- |
| `w` / `s` | Turn the dial |
| `d` | Press the dial |
| `a` | Right button |

### Try a build without flashing

Copy `HDZGOGGLE` from `build_boxpro/out/` to the root of the SD card and put this `develop.sh` next to it:

```sh
#!/bin/sh

if [ -e /mnt/extsd/HDZGOGGLE ]; then
	/mnt/extsd/HDZGOGGLE &
else
	/mnt/app/app/HDZGOGGLE &
fi
```

Delete `develop.sh` to go back to the installed version.

## Credits

- [HDZero Goggle](https://github.com/hd-zero/hdzero-goggle) and everyone who worked on it
- [Ripples](https://github.com/LVTY-AI/hdzero-goggle) for inspiration
- [Barlow](https://github.com/jpt/barlow) is the font in the menu ([license](LICENSE-Barlow.txt))

## License

[MIT](LICENSE)

---

A lot of the code was written with the help of AI. I test it on my own goggles.
