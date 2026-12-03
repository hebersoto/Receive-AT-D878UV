# Receive-AT-D878UV: analog APRS receive for the AnyTone AT-D878UV

![AT-D878UV decoding an APRS packet](images/popup-demo.png)

If you have an AnyTone AT-D878UV **without** the Bluetooth / APRS option, you already
know it can transmit analog APRS but cannot receive it. This firmware changes that. It
adds analog APRS **receive** (1200-baud AFSK, the normal VHF APRS) to the plain D878UV,
decodes the packets on the radio, and shows them on the screen: who sent it, whether it
came in direct or through a digipeater, and the message text, in color. It also keeps a
short list of the last few stations you heard, with the distance and direction to each.

No extra hardware, no board swap, no soldering. It is a firmware flash. Voice and your
analog channels keep working as before.

It is a work in progress, and it is decoding real packets off the air today.

— KP3M

## What it does

- Receives and decodes analog APRS (AFSK1200 / AX.25) on any analog channel or VFO.
- Pops up each received packet for about 3.5 seconds, color coded:
  - **Sender callsign** in yellow
  - **Direct** (green) or **Via** (red), plus the **digipeater** that repeated it (yellow)
  - **Message / comment** in white
- Cleans up the text. The timestamp and GPS coordinates are taken out of position
  reports, so you see the station's message.
- A newer packet replaces the one on screen right away.

## The station list

The firmware remembers the last five stations it heard. A short press of the **PF2** key
opens the list, with the most recent station at the top. Move through it with the up and
down keys, and press **Menu** on a station to open its detail:

- the callsign and how many packets you have heard from it
- how long ago the last one arrived
- the distance and compass direction to the station when the radio has its own GPS fix;
  the unit follows the APRS Alt Data setting in the CPS (Feet or Meter)
- whether it came in direct or through a digipeater, and which one
- the station's comment

Press **Exit** to go from a detail back to the list, and once more to close the list.
Hearing a station again moves it back to the top.

Mobile stations that beacon in the Mic-E format are decoded as well, so their distance
and direction show up like any other station.

## Tested on

An AT-D878UV running **firmware 4.00** (hardware 1.00). It is built from the 4.00 image,
so 4.00 is what it is verified against. See **Compatibility** below for other starting
firmware versions.

## Compatibility

- **Radio:** the original **AnyTone AT-D878UV / D878UV PLUS** (the "version 1" model). It
  is **NOT** for the **AT-D878UVII / D878UVII PLUS** ("version 2"), which is a different
  radio. Do not flash this on it.
- **Starting firmware does not matter.** This is a modified **4.00** image, and flashing
  replaces the whole application image. The original D878UV firmware line is
  `1.xx -> 3.00–3.08 -> 4.00`, and 4.00 is AnyTone's successor to 3.08, so a radio on any
  of those (1.xx, 3.xx, or 4.00) flashes up to this build. Only 4.00 has been tested so
  far; other starting versions are untested, and testers are welcome.
- **After flashing, program the radio with CPS 4.00.** The CPS version has to match the
  firmware on the radio.
- **Back up your codeplug first.** A firmware version change erases it (MCU reset) and
  needs a factory reset after the update.

## What it was built for

This runs on the radio's own processor, a **GD32F303 (ARM Cortex-M4)** on the D878UV main
board (pictured in `images/board.jpg`). The whole receive chain runs on that chip with no
added hardware: sampling the audio, demodulating AFSK1200, framing AX.25, and checking the
CRC.

## Release

**Version 4.0b, alpha.** This adds the station list described above to the 4.0a receive
build. It is an early test release, so expect rough edges.

## Known issues

- The list holds five stations at a time.
- Distance and direction need a GPS fix on the radio. Without one, the detail shows
  `Dist --`.
- Some radios add a short device code to the end of the comment (for example a trailing
  `_"`). That code can still appear on the detail for now.

## Flashing

> **IMPORTANT: BACK UP YOUR CODEPLUG FIRST.** Before you flash anything, read your
> codeplug out of the radio with the CPS and save it. Flashing has not erased the codeplug
> in testing, but keep a backup so you can restore your channels and settings if anything
> goes wrong.

The firmware files are in [`firmware/`](firmware/). Load it the same way you load any
AnyTone firmware update.

1. **Back up your codeplug first** with the CPS (this process is not known to erase it,
   but back it up anyway).
2. Turn the radio **off**.
3. Hold **PF1** (the top function key next to PTT) **+ PTT** together, and while holding
   them, turn the radio **on**. The screen stays dark. It is now in firmware-update mode.
4. Flash with either tool:
   - **Windows (official):** use the AnyTone firmware update tool from the matching D878UV
     4.00 CPS/firmware bundle, select `firmware/D878UV_V4.00_20250725.spi`, and write it.
   - **Linux (community):** a community Python flasher works over the radio's USB serial
     port, for example `python3 flashfirmware.py firmware/D878UV_V4.00_20250725.spi
     /dev/ttyACM0` (the `.CDD` and `.CDI` must sit next to the `.spi`).
5. When it finishes, turn the radio off, then hold **PF1 + PTT** while turning it on again
   to run the installer. Let it finish and reboot.

After it boots, Radio Info shows firmware **Ver 4.0B**.

## If something goes wrong

This firmware should not harm the radio. It only replaces the normal application image and
**does not touch the bootloader**. The bootloader is what runs the firmware-update mode, so
with it left alone, the radio can always be put back into update mode and recovered.

If the radio misbehaves, **flash the stock 4.00 firmware** back the same way, and it
returns to factory behavior. You can download the official D878UV 4.00 firmware from
AnyTone or your dealer.

## DMR and analog channels

This has **not** been checked for any effect on DMR channels. It is not expected to affect
them, but it has not been verified. It does **not** affect analog voice channels; they work
normally.

## Testers welcome

If you try it, feedback is appreciated. Found a problem? Please open an issue here on
GitHub with your radio's versions and what you were doing.

## The radio used for this work

```
Firmware Ver   : Ver 4.00
Hardware Ver   : Ver 1.00(GD)
Lange Ver      : Ver 1.00
Pic Ver        : Ver 1.21
Radio Data Ver : 1.00
Sct 3258 Ver   : V2.01.07BA
```

## Build from source

Source is in [`src/`](src/). It builds with the `arm-none-eabi` GCC toolchain and patches
a stock D878UV 4.00 image:

```
cd src
make                 # builds hook.bin
make test            # host self-test of the decoder
python3 build_image.py "<folder with the stock 4.00 .CDD/.CDI/.spi>" hook.elf hook.bin <out>
```

## Credits

The analog APRS (AFSK1200) receive code in this firmware is based on the demodulation
approach of the **Dire Wolf** software TNC by **John Langner, WB2OSZ**
(https://github.com/wb2osz/direwolf), in particular its PLL bit-timing recovery and
decision filtering, reimplemented here for the radio's GD32/ARM processor. Dire Wolf is
licensed under the GPL-2.0. Thanks to WB2OSZ and the Dire Wolf contributors.

## License

The original source in `src/` is released under the **GNU General Public License v2.0**
(see `LICENSE`). It is GPL-2.0 because the AFSK1200 receive code derives from the GPL-2.0
Dire Wolf project (see **Credits**).

Note: the firmware image under `firmware/` is a modified AnyTone factory image and contains
AnyTone's proprietary firmware. The GPL covers only the original code in this project, not
the vendor firmware.

---

**USE AT YOUR OWN RISK. THIS FIRMWARE IS NOT OFFICIAL, IS PROVIDED WITH NO WARRANTY OF ANY
KIND, AND THE AUTHOR IS NOT RESPONSIBLE FOR ANY DAMAGE TO YOUR RADIO OR ANY OTHER LOSS.**
