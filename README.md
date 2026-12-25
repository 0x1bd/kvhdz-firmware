# kvhdz-firmware

Custom firmware for the HDZero BoxPro, based on the official
[HDZero goggle firmware](https://github.com/hd-zero/hdzero-goggle) 9.6.0-rc1.
It focuses on a steadier analog picture, quicker controls and safer updates.

![Main menu](docs/images/menu.png)

This is an unofficial project and not supported by HDZero. It is only tested on a plain BoxPro.
The BoxPro+ has no menu for Wi-Fi and ELRS binding in this version. The code for the other goggles is
still here with the old menu and builds, but nobody has tried it on them.
**Flash it at your own risk** and keep an official firmware file around.

## What is different

### Analog

- **Less rolling.** The picture is held in place for longer when the signal breaks up.
- **Filters.** `Normal`, `Soft`, `Sharp`, `Range` and `Stock`, under `Picture`. Open
  `With live video` there to see the change right away. `Range` smooths the picture the most and
  holds on the longest. It does not make the receiver itself more sensitive. `Stock` is the original
  behavior.
- **Own image settings.** Brightness, saturation and contrast are saved separately for analog.
- **Channel picker.** Choose the band first and then the channel, with the frequency shown.

![Channel picker](docs/images/channel-picker.png)

### Menu

- **New design.** The whole menu is new, from the channel map to the video player. Turn the dial to
  choose, press it to open or change something, press the right button to go back and hold the dial
  to fly.
- **Channel map.** The menu opens with all channels and shows which ones are in use.
- **Videos.** The list shows a picture of every recording. Press one to play, mark or delete it.
- **Start.** `At start` under `System` chooses between scanning, going straight to the live video and
  staying in the menu. Turning or pressing the dial stops the scan.
- **Lists** open where you left them. Turn off `Remember place` under `System` to always start at the top.
- **Messages.** Button actions show a short message, such as `Recording started` or `SD card full`.
- **Battery.** The battery warning builds up gradually, and full batteries no longer get the wrong cell count.

### Updates and reliability

- The firmware file is checked before anything is written.
- The receiver and video chips are read back after flashing. A bad write is tried once more and then
  reported, instead of ending in "Update complete".
- Successful updates are no longer sometimes shown as `FAILED`.
- Settings are kept if the power is lost while they are being saved.

## Install

1. [Build the firmware](#build) and copy the `HDZERO_BOXPRO-….bin` file to the SD card.
2. Use a charged battery. Losing power during an update can damage the installation.
3. Open **System**, then **Firmware** and **Update** in the goggle menu and select the file.
4. Wait for "Update complete", then turn the goggles off and on again.

The Firmware page shows the installed version, which ends in the commit it was built from.
To go back, install an official BoxPro firmware file the same way.

If it says **"Chip failed"**, keep the goggles powered on and run the update again.

### Recovery

If the screen stays black after an update, the chips can be written from the SD card at startup:

1. Unpack the `.bin` file, which is a tar archive.
2. Copy the two chip files to the root of the SD card, named exactly `HDZBOXPRO_RX.bin` and
   `HDZBOXPRO_VA.bin`.
3. Turn the goggles on with the card inserted and leave them on for a few minutes.

The files are deleted from the card afterwards. This only works while the goggles still start up.

## Build

You need Linux with CMake and Make. Unpacking the repository on Windows can damage some files.

```sh
git clone https://github.com/0x1bd/kvhdz-firmware.git
cd kvhdz-firmware
./setup.sh
make -C build_boxpro clean all -j$(nproc)
```

`setup.sh` offers to download the toolchain and deletes existing `build_*` directories.
The firmware ends up in `build_boxpro/out/`. For the other goggles, use `build_goggle` or
`build_goggle2` instead.

There is also a [devcontainer](https://code.visualstudio.com/docs/devcontainers/containers) for
VS Code, and `nix build .#goggle-app` for the first HDZero Goggle.

## Emulator

The menu runs on a normal computer, without goggles. This needs a compiler, CMake and SDL2
(`build-essential`, `cmake` and `libsdl2-dev` on Debian).

```sh
cmake . -Bbuild_emu -DEMULATOR_BUILD=ON -DCMAKE_BUILD_TYPE=Debug -DHDZ_BOXPRO=ON
make -C build_emu -j$(nproc)
cd build_emu && ./HDZGOGGLE
```

| Key | Goggles |
| --- | --- |
| `w` / `s` | Turn the dial up / down |
| `d` | Press the dial |
| `a` | Right button |

## Run without flashing

To try a build without installing it, copy `HDZGOGGLE` from `build_boxpro/out/` to the root of the
SD card, together with this `develop.sh`:

```sh
#!/bin/sh

if [ -e /mnt/extsd/HDZGOGGLE ]; then
	/mnt/extsd/HDZGOGGLE &
else
	/mnt/app/app/HDZGOGGLE &
fi
```

The goggles run `develop.sh` at startup instead of the installed app. Remove it to go back to normal.

## Credits and license

Built on the work of the [HDZero Goggle project](https://github.com/hd-zero/hdzero-goggle) and its
contributors. Available under the [MIT License](LICENSE).

For questions about the goggles themselves, see the official
[Discord](https://discord.gg/kGsnEDMb2V) or [Facebook group](https://www.facebook.com/groups/hdzero).
