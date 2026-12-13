# RP2350 USB digital audio input

**English** | [Français](README.fr.md)

A **cheap USB digital audio input**: a few-euro RP2350 board and a Toslink receiver are enough to bring an S/PDIF source into a computer. Plugged in over USB, the board shows up as a **recording sound card**, driverless on Linux.

Typical use: an **input for [CamillaDSP](https://github.com/HEnquist/camilladsp)** on a small Linux computer (TV box running Armbian, Raspberry Pi…), to process a CD player, a TV or a network player. The project started as the input of a home-made jukebox (X96 Max+ / MPD / CamillaDSP), hence the repository and USB device names.

Lean firmware built from parts of [DSPi](https://github.com/WeebLabs/DSPi) (USB capture driver) and [pico_spdif_rx](https://github.com/elehobica/pico_spdif_rx) (S/PDIF receiver).

## Status: v1 — one S/PDIF input

- 1 S/PDIF (Toslink) input on **GP15**.
- **UAC1** USB sound card, 2 channels, **24-bit**, **44.1 / 48 / 88.2 / 96 kHz**, asynchronous endpoint (the board follows the source clock, no resampling).
- **Bit-transparent**: source samples are passed through unchanged (a 16-bit source arrives zero-padded in the 24-bit format).
- **Safety**:
  - if the host records at a different rate than the source, the board sends **silence** at the requested rate (never audio at the wrong speed);
  - **non-PCM** streams (Dolby Digital, DTS…) are **muted**.

Planned next, step by step: analog input (WM8782 over I2S), source selection from buttons and from the computer, source LEDs and relays.

## Wiring

| Toslink receiver | RP2350 board |
|---|---|
| Data out | **GP15** |
| VCC | **3V3** |
| GND | GND |

Power the receiver from **3.3 V** if you can (DLR1160, PLR135…). If it only works on 5 V (TORX147…), put a divider on the data line (e.g. 1 kΩ in series and 2.2 kΩ to ground): RP2350 GPIO 5 V tolerance is only guaranteed on recent chips (stepping A4), and only while the board is powered.

## Status LED

The WS2812 RGB LED of the TENSTAR RP2350-USB board (GPIO 22) shows the reception state and the source sample rate.

| LED | Meaning |
|---|---|
| white, slow blink | USB not yet recognised by the host |
| off | USB suspended |
| dim red, steady | no S/PDIF signal |
| orange, fast blink | non-PCM stream (Dolby, DTS…): muted |
| **rate colour**, steady | audio is going to the host |
| rate colour, slow blink | signal present, but the host is not recording |
| rate colour, alternating with red | the host records at a different rate than the source: it receives silence |

Source sample rate colour:

| Rate | Colour |
|---|---|
| 44.1 kHz | green |
| 48 kHz | blue |
| 88.2 kHz | cyan |
| 96 kHz | purple |
| other (unsupported) | yellow |

If red and green are swapped, your LED expects R,G,B order: rebuild with `-DJBI_STATUS_LED_RGB_ORDER=ON`.

## Building

Requirements: `cmake`, `ninja` (or `make`), `python3`, `gcc-arm-none-eabi`, and the [pico-sdk](https://github.com/raspberrypi/pico-sdk) with its TinyUSB submodule. Tested with SDK **2.2.0** and **2.3.1**.

```bash
git clone --recurse-submodules https://github.com/Microguy31/JukeBox-USB-Audio-input.git
cd JukeBox-USB-Audio-input
export PICO_SDK_PATH=~/pico-sdk          # path to your pico-sdk
cmake -B build -G Ninja -DPICO_BOARD=pico2
cmake --build build
```

Output: `build/jukebox_usb_audio_input.uf2`.

With VS Code and the **Raspberry Pi Pico** extension: *Import Project*, then *Compile Project*.

Configuration options (add them to the `cmake -B build …` command):

| Option | Default | Purpose |
|---|---|---|
| `-DJBI_SPDIF_RX_PIN=<gpio>` | 15 | S/PDIF input pin |
| `-DJBI_STATUS_LED_PIN=<gpio>` | 22 | WS2812 RGB status LED (-1 = none) |
| `-DJBI_STATUS_LED_BRIGHTNESS=<1..255>` | 32 | maximum LED brightness |
| `-DJBI_STATUS_LED_RGB_ORDER=ON` | OFF | LED in R,G,B order instead of G,R,B |
| `-DJBI_DEBUG_UART=ON` | OFF | debug messages on UART0 (GP0 = TX, 115200 baud) |

## Flashing

Hold the **BOOT** button while plugging the board in: an `RP2350` drive appears. Copy the `.uf2` file to it; the board reboots by itself.

## Testing on Linux

1. **Is the card detected?**

   ```bash
   lsusb | grep 1209:0001
   arecord -l                      # card "JukeBoxInput"
   cat /proc/asound/JukeBoxInput/stream0
   ```

   `stream0` should list an `S24_3LE` capture, 2 channels, rates 44100, 48000, 88200 and 96000, endpoint `0x81 (1 IN) (ASYNC)`.

2. **Record 10 s** at the source rate (44100 for a CD):

   ```bash
   arecord -D hw:JukeBoxInput -f S24_3LE -c 2 -r 44100 -d 10 test.wav
   ```

   Then play `test.wav`, or open it in Audacity.

3. **Listen live** on the computer's sound card:

   ```bash
   arecord -D hw:JukeBoxInput -f S24_3LE -c 2 -r 44100 | aplay
   ```

4. **Check the safety**: record at 48000 with a 44.1 kHz source. You should get silence, with the LED alternating green and red.

If something goes wrong, build with `-DJBI_DEBUG_UART=ON` and connect a USB-serial adapter to GP0 (TX) and GND: the board reports S/PDIF lock, the rate requested by the host, and a summary every 5 s (overflows, buffer underruns).

**Nicer name in `lsusb`**: `lsusb` shows the name from its USB ID database, i.e. "pid.codes Test PID". To show your own name, add a local udev hwdb entry:

```bash
sudo tee /etc/udev/hwdb.d/60-jukebox.hwdb <<'EOF'
usb:v1209p0001*
 ID_VENDOR_FROM_DATABASE=Microguy31
 ID_MODEL_FROM_DATABASE=JukeBox USB Audio Input
EOF
sudo systemd-hwdb update
```

## USB identity

`1209:0001` is the **test** ID from [pid.codes](https://pid.codes), free for private use and development. A dedicated PID (1209:2A0D) has been requested from pid.codes.

The USB serial number is the unique flash ID: it differs from board to board (handy for udev rules). The product name `JukeBoxInput` gives Linux a stable ALSA card name, `hw:JukeBoxInput`.

## License and credits

- This project is licensed under **GPL-3.0** (see `LICENSE`).
- `src/uac1_capture.c` and the USB descriptor layout are derived from **DSPi** by WeebLabs (GPL-3.0-or-later).
- S/PDIF decoding uses **pico_spdif_rx** by Elehobica (BSD-2-Clause), as a submodule in `lib/pico_spdif_rx` (v0.9.4).
- The LED PIO program (`src/ws2812.pio`) comes from Raspberry Pi's **pico-examples** (BSD-3-Clause).
