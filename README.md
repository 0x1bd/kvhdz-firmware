# kvhdz-firmware

Custom firmware for the HDZero BoxPro. Based on the official
[HDZero goggle firmware](https://github.com/hd-zero/hdzero-goggle) 9.6.0-rc1.

https://github.com/user-attachments/assets/2fcc1c2e-ac1f-4b81-8dd3-6e4c7f466465

Only tested on a normal BoxPro. Never tried it on a BoxPro+, and there is no menu for Wi-Fi and ELRS binding.
Goggle 1 and 2 still build with the old menu, but that's untested too.

**[Download the latest version](https://github.com/0x1bd/kvhdz-firmware/releases/latest)** and see [how to install it](#install).

**This is unofficial, flash it at your own risk.** Keep an official firmware file around so you can go back.

## Features

### Analog

- Less rolling when the signal gets bad
- Filters: `Normal`, `Soft`, `Sharp`, `Range` and `Stock` (the original look)
- Brightness, contrast and saturation are saved separately from HDZero
- Channel picker while flying: select the band, then the channel

`Range` holds on to a bad picture the longest. It doesn't give you more actual range.

![Channel picker](docs/images/channel-picker.png)

### Menu

- Completely new menu
- Shows which channels are in use
- Video list with previews. You can play, mark and delete recordings
- Short messages on screen, like `Recording started` or `SD card full`
- Channel, voltage, recording time and signal in a strip at the top while flying
- The battery warning gets stronger the emptier the battery is
- Own start screen with a loading bar, and the menu is ready sooner. The white HDZERO logo still shows for the first
  few seconds

You can pick what the strip shows and move it in `OSD` > `Goggle info`. Press the dial while flying to hide it, warnings
still show up.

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
| Hold the dial | Fly |
| Right button | Back |

Don't want it to scan at every start? Set `System` > `At start` to `Menu` or `Live video`.

To use the menu with only the dial, set `Goggles` > `Buttons` > `Hold in menu` to `Back`. To fly, keep going
back until you see the channels, then press.

Lists open where you left them. Turn off `System` > `Remember place` if you don't like that.

### If the goggles don't start

Turn the dial or press the button on the start screen to see what they are doing. After 30 seconds they save that to
the SD card as `start-log.txt`.

### Signal meter

The signal in the strip can be adjusted to your analog setup in `System` > `Signal meter`. It measures on the analog channel
you're on.

1. Turn your drone off and select `Drone off`.
2. Turn it on, keep it close and select `Drone on`.

## Install

1. Download the `HDZERO_BOXPRO-kvxd-….bin` file from the
   [latest release](https://github.com/0x1bd/kvhdz-firmware/releases/latest) and copy it to your SD card. Don't rename it.
2. Use a charged battery. Don't lose power while it's flashing.
3. Go to `System` > `Firmware` > `Update` and select the file. On the official firmware it's `Firmware` > `Update Goggle`.
4. Wait for "Update complete", then turn the goggles off and on again.

> [!NOTE]
> The menu can be slow for a second on the first start after an update. It should be gone on the next start.

To go back, install an official BoxPro firmware the same way.

The start screen puts one small file into the goggles' system, `/etc/init.d/rc.log`. It stays there when you go back,
but doesn't do anything then.

### It says "Chip failed"

Leave the goggles on and run the update again.

### The screen stays black

This only works if the goggles still start up.

1. Unpack the `.bin` file, it's just a tar archive.
2. Copy the two chip files to the root of the SD card. They have to be named `HDZBOXPRO_RX.bin` and
   `HDZBOXPRO_VA.bin`.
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

### Release

```sh
git tag 1.0.0
git push origin 1.0.0
```

GitHub builds the firmware and puts it on the releases page. Every push to `main` is built too, those files are on the
[Actions](https://github.com/0x1bd/kvhdz-firmware/actions) page.

## Credits

- [HDZero Goggle](https://github.com/hd-zero/hdzero-goggle) and everyone who worked on it

## License

[MIT](LICENSE)
