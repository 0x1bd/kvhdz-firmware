# kvhdz-firmware

Custom firmware for the HDZero BoxPro and Goggle 1 and 2. Based on the official
[HDZero goggle firmware](https://github.com/hd-zero/hdzero-goggle) 9.6.0-rc1.

https://github.com/user-attachments/assets/9e455d34-81ca-43df-8620-c13fbceb331e

**[Download the latest version](https://github.com/0x1bd/kvhdz-firmware/releases/latest)**

This is unofficial, flash it at your own risk. I test it on a normal BoxPro. Goggle 1 and 2 support is experimental, and
the Goggle 1 files have never been tested on real goggles. There is no menu for Wi-Fi.

## Features

- Less rolling on analog when the signal gets bad
- Analog filters: `Normal`, `Soft`, `Sharp`, `Range` and `Stock` (not on Goggle 1)
- Separate brightness, contrast and saturation for analog and HDZero
- Small, transparent OSD that you can move and change while you see the video
- Channel picker while flying: select the band, then the channel
- Video player with previews. You can cut and mark recordings, and delete several at once
- HDZero recordings without the OSD, with separate `.osd` and `.srt` files to add it later
- Your name in the OSD, your own menu and OSD colors, and three opening animations
- Can replace the oldest videos when the SD card is full
- ELRS backpack: bind it, start its Wi-Fi or send the channel to your VTX (not on the normal BoxPro)
- Faster start
- Full batteries no longer get the wrong cell count
- Updates are checked before and after flashing, and no longer show `FAILED` when they worked
- Settings survive losing power while saving

`Range` tries to hold on to a bad picture the longest. It doesn't give you more actual range.

![Menu](docs/images/menu.png)

![Channel picker](docs/images/channel-picker.png)

## Install

1. Download the file for your goggles from the
   [latest release](https://github.com/0x1bd/kvhdz-firmware/releases/latest) and copy it to your SD card. Don't rename it.

   | Goggles | File |
   | --- | --- |
   | BoxPro | `HDZERO_BOXPRO-kvxd-….bin` |
   | Goggle 1 | `HDZERO_GOGGLE-EXPERIMENTAL-kvxd-….bin` |
   | Goggle 2 | `HDZERO_GOGGLE2-EXPERIMENTAL-kvxd-….bin` |

   Only copy the file for your goggles.
2. Use a **charged** battery. Don't lose power while it's flashing.
3. On the official firmware, go to `Firmware` > `Update Goggle` and select the file. If you already have this one, it's  `System` > `Firmware` > `Update`.
4. Wait for "Update complete", then turn the goggles off and on again.

The menu can be laggy for a second on the first start after an update.

To go back, install an official firmware the same way. One small file, `/etc/init.d/rc.log`, stays on the goggles. It shouldn't affect anything.

### Coming from Ripples 2.0.0 or newer

It only installs its own updates, so go back to Ripples 1.2.3 first. This resets your settings.

- **With Wi-Fi:** Leave the SD card in and pick 1.2.3 in `Firmware` > `Browse Releases`.
- **Without Wi-Fi:** Use `Firmware` > `Browse Releases` > `Offline update request` with an SD card in. Select the file it saves on the [Ripples releases page](https://lvty.ai/ripples/releases/) under 1.2.3, copy the file you get back to the SD card and install it with `Updates on SD card`.

## Usage

| Input          | What it does                               |
| -------------- | ------------------------------------------ |
| Turn the dial  | Select                                     |
| Press the dial | Open or change. While flying: hide the OSD |
| Hold the dial  | Back, or fly from the top of the menu      |
| Right button   | The same as holding the dial               |

You can change what the buttons do in `Goggles` > `Buttons`.

- **OSD:** `OSD` > `Goggle OSD`. Warnings still show when it's hidden.
- **Add the OSD later (HDZero only):** In `Recording`, set `File type` to `MP4`, then `OSD` to `Separate`. Then open the video in the [Walksnail OSD tool](https://github.com/avsaase/walksnail-osd-tool). For an action cam video, turn on `Chroma key` there and put the result over your video in a video editor.
- **Antenna tracker:** Shows where the drone is, so that you can point your antennas at it. Needs a drone with GPS.
  1. Turn on `OSD` > `Goggle OSD` > `Antenna tracker`. With HDZero, also show the coordinates in the OSD of your drone. Analog needs an ELRS backpack that passes them on, the official one does not yet.
  2. Turn the drone on where you will stand and wait for `Move drone away`.
  3. Put it at least 15 m away, look at it and double press the right button (`Center head`).
  4. Keep the dot between the two lines.
- **Picture:** `Picture` > `Adjust live`
- **Customization:** `Goggles` > `Customization`. Your name in the OSD, the colors and the opening animation.
- **No scan at every start:** Set `System` > `At start` to `Menu` or `Live video`.

## Troubleshooting

**It says "Chip failed" or "Update failed":** Leave the goggles on and run the update again.

**The goggles don't start:** Turn the dial or press the button on the start screen to see the kernel logs. After 30 seconds, the log gets saved to the SD card as `start-log.txt`.

**The screen stays black:** This only works if the goggles still start up.

1. Unpack the `.bin` file, it's just a tar archive.
2. Copy `md5sums` and the two chip files to the root of the SD card. The chip files have to be renamed to `HDZBOXPRO_RX.bin` and `HDZBOXPRO_VA.bin`, or `HDZGOGGLE_RX.bin` and `HDZGOGGLE_VA.bin` on Goggle 1 and 2.
3. Turn the goggles on with the card inserted and wait a few minutes. The chip files are deleted from the card when it's done.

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

`w` and `s` turn the dial, `d` presses it and `a` is the right button.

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
- [Ripples](https://github.com/LVTY-AI/hdzero-goggle) for inspiration and several bug fixes
- [Barlow](https://github.com/jpt/barlow) is the font in the menu ([license](LICENSE-Barlow.txt))

A lot of the code was written with the help of AI. I test it on my own goggles.

## License

[MIT](LICENSE)
