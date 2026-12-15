# RP2350 USB digital audio input

**English** | [Français](README.fr.md)

A **cheap USB digital audio input**: a few-euro RP2350 board and up to three Toslink receivers bring S/PDIF sources into a computer, and an I2S ADC board (WM8782) behind up to four relays adds four analog inputs. Plugged in over USB, the board shows up as a **recording sound card**, driverless on Linux.

Typical use: an **input for [CamillaDSP](https://github.com/HEnquist/camilladsp)** on a small Linux computer (TV box running Armbian, Raspberry Pi…), to process a CD player, a TV or a network player. The project started as the input of a home-made jukebox (X96 Max+ / MPD / CamillaDSP), hence the repository and USB device names.

Lean firmware built from parts of [DSPi](https://github.com/WeebLabs/DSPi) (USB capture driver, I2S receiver) and [pico_spdif_rx](https://github.com/elehobica/pico_spdif_rx) (S/PDIF receiver).

## Status: v5 — 3 S/PDIF inputs, 4 analog inputs, front panel, control from the computer

- 3 S/PDIF (Toslink) inputs on **GP15, GP14 and GP26**. A single decoder follows the selected input (switching takes about half a second); the other inputs are only watched for a signal.
- 1 **I2S input** for an ADC board running as clock master (WM8782 tested setup below) on **GP27 / GP28 / GP29**; its sample rate is detected automatically.
- **ADC at 88.2 kHz delivered at 44.1 kHz** (default): the RP2350 halves the rate with a linear-phase half-band filter, flat within ±0.00003 dB up to 20 kHz, with more than 110 dB of rejection above 24.1 kHz (so nothing folds back into the audible band). A CD player on S/PDIF and the analog input then share the same rate, hence the same CamillaDSP settings. Optionally, 96 kHz → 48 kHz.
- **4 analog inputs** chosen by relays in front of the ADC (relay drives on GP3 to GP0), switched without clicks: the old relay opens before the new one closes, and the sound is muted for 0.2 s.
- **Source selection**: automatic mode (the last S/PDIF source switched on wins) or manual mode; **Up / Down buttons** on GP7 / GP8, both together switch between auto and manual (see *Source selection*).
- **Front panel LEDs**: one per S/PDIF input (GP6, GP5, GP4) and one per analog input (on its relay pin). Exactly one LED is lit: the selected source.
- **Low sound warning**: when the selected source has a signal but stays below −60 dBFS for 10 s (a gap between tracks is not enough), the RGB LED gives a brief white flash every 2 s.
- **Control from the computer**: the board is also a USB serial port. The computer reads the state (selected source, rate, inputs with a signal, low sound…) and the levels, selects the source and the mode, gets the debug messages, and can reboot the board for flashing (see *Control port*). A service for the computer (`host/`) loads the matching CamillaDSP profile for each source, handles MPD as one more source, and comes with a source selector for a web page.
- **UAC1** USB sound card, 2 channels, **24-bit**, **44.1 / 48 / 88.2 / 96 kHz**, asynchronous endpoint (the board follows the source clock, no resampling).
- **Bit-transparent**: source samples are passed through unchanged (a 16-bit source arrives zero-padded in the 24-bit format), except the ADC's when its rate is halved.
- **Safety**:
  - if the host records at a different rate than the source, the board sends **silence** at the requested rate (never audio at the wrong speed);
  - **non-PCM** streams (Dolby Digital, DTS…) are **muted**.

**Tested on the board**: S/PDIF capture, the analog input and the low sound warning. **Not tested yet**: the front panel LEDs, the relays, several S/PDIF inputs at the same time, and the control port with its service (v5, tested on a PC with simulated hardware only).

Planned next: the dedicated USB ID (1209:2A0D) once pid.codes grants it.

## Wiring

### S/PDIF inputs

| Toslink receiver | RP2350 board |
|---|---|
| Data out, input 1 | **GP15** |
| Data out, input 2 | **GP14** |
| Data out, input 3 | **GP26** |
| VCC | **3V3** |
| GND | GND |

One receiver per input; an unused input can stay unconnected (internal pull-down). Power the receivers from **3.3 V** if you can (DLR1160, PLR135…). If it only works on 5 V (TORX147…), put a divider on the data line (e.g. 1 kΩ in series and 2.2 kΩ to ground): RP2350 GPIO 5 V tolerance is only guaranteed on recent chips (stepping A4), and only while the board is powered.

### Analog input (WM8782 ADC board)

| ADC board (J2 output header) | RP2350 board |
|---|---|
| B (BCLK) | **GP27** |
| LR (LRCLK) | **GP28** |
| D (data) | **GP29** |
| M (MCLK) | not connected |
| G | GND |

The ADC board's logic is 3.3 V (WM8782 DVDD): direct connection.

**ADC board settings** (WM8782 board with two oscillators, jumpers J1 / J3 and a 4-way three-position switch S1):

- **Master mode**: the board makes its own clocks from its crystals; the RP2350 only listens. **J3 on M** keeps the on-board oscillator as the clock source.
- **J1 on 22** (22.5792 MHz → 88.2 kHz, **delivered at 44.1 kHz**) or **on 24** (24.576 MHz → **96 kHz**, or 48 kHz with the `JBI_ADC_96K_TO_48K` option).
- **S1**: four three-position switches, numbered 1 to 4 on the switch body, positions **+** / **0** (middle) / **−**. Mapping from the seller's table:

  | S1 | WM8782 pin | + | 0 (middle) | − | Setting |
  |---|---|---|---|---|---|
  | 1 | M/S (20) | master | – | slave | **+** |
  | 2 | FORMAT (9) | left-justified | I2S | right-justified | **0** |
  | 3 | FSAMPEN (8) | 88.2 / 96 kHz | 176.4 / 192 kHz | 48 kHz mode | **+** |
  | 4 | IWL (7) | 20-bit | 24-bit | 16-bit | **0** |

  In master mode the WM8782 always runs at MCLK / 256, or MCLK / 128 with switch 3 in the middle (datasheet). So with this board's crystals, switch 3 on **−** does not give 44.1 / 48 kHz, despite the seller's table: the board stays at 88.2 / 96 kHz, with the ADC set up for 48 kHz, outside its specifications. In the middle, the board runs at 176.4 / 192 kHz, which this firmware refuses (yellow LED): 192 kHz 24-bit stereo does not fit in a full-speed USB Audio Class 1 stream.
- Input level: the board's input network (10 kΩ / 4.7 kΩ around the WM8782's internal op-amp) gives about **2 Vrms full scale**: line-level sources connect directly.

### Front panel: buttons, LEDs, relays

| RP2350 board | Connect |
|---|---|
| **GP7** | **Up** push button to GND |
| **GP8** | **Down** push button to GND |
| **GP6, GP5, GP4** | LED of S/PDIF input 1, 2, 3 (LED + 1 kΩ resistor to GND) |
| **GP3, GP2, GP1, GP0** | relay of analog input 1, 2, 3, 4 (and its LED) |

The buttons use the internal pull-ups. A GPIO cannot drive a relay coil: use a transistor (with a flyback diode) or a relay module. Many modules switch on when their input is **low** ("low level trigger"): build with `-DJBI_RELAY_ACTIVE_LOW=ON`, and use the module's own LEDs. Use one double (DPDT) signal relay per analog input to switch left and right; the relay outputs all go to the ADC board's input (J4). An input that is not wired can be disabled with `-DJBI_ANALOGn_PIN=-1` (analog input 1 always exists, with or without a relay). The debug UART uses GP0: in a `JBI_DEBUG_UART` build, analog input 4 is disabled.

**Powering the ADC board**: its 78M05 regulator needs at least ~7 V on V+. To run it from USB 5 V instead, **bridge the 78M05's input and output** (its two outer pins; the tab/middle pin is ground) and feed V+ from the RP2350 board's 5 V, ideally through a small RC filter (4.7 Ω in series + 470 µF to ground) to keep USB noise off the ADC's analog supply. The LM1117-3.3 that supplies the digital side still has enough headroom.

### Source selection

Seven sources, in this order: S/PDIF 1, 2, 3, then analog inputs 1, 2, 3, 4. **Up** moves to the next one, **Down** to the previous one (a press counts when the button is released). **Up and Down together** switch between **auto** and **manual** mode; the board starts in auto mode.

- An S/PDIF input counts as **on** once its signal has been there for 300 ms without a break, and as **off** after 2 s without signal (no flapping on track or rate changes). Most devices send S/PDIF continuously as soon as they are switched on, even when paused: "on" means the source is switched on, not that music is playing. The board cannot tell whether an analog source is on.

**Auto mode**

- **The last S/PDIF source switched on wins.** If two come on together, the first in the order 1, 2, 3 wins.
- If the selected source goes off, the board falls back to the last S/PDIF source switched on that is still on, otherwise to the last analog input chosen.
- Up / Down go through the S/PDIF sources that are on and the analog inputs (as long as the ADC clocks are present), so the turntable can be heard while the TV is on. This choice holds until an S/PDIF source is switched on (it takes over) or the selected source goes off.

**Manual mode**

- Nothing changes by itself. Up / Down go through all seven inputs, even those without signal, so a source can be chosen before it is switched on.

In both modes, a non-PCM S/PDIF stream stays selected (muted, orange LED) so the problem is visible: press Up or Down to move on.

When the source changes, the host has to record at the new source's rate (e.g. switch CamillaDSP profile): until then it receives silence. With the ADC delivered at 44.1 kHz and 44.1 kHz S/PDIF sources (CD players), the rate never changes.

## Status LED

The WS2812 RGB LED of the TENSTAR RP2350-USB board (GPIO 22) shows the reception state and the sample rate of the **selected source** (S/PDIF or ADC).

| LED | Meaning |
|---|---|
| white, slow blink | USB not yet recognised by the host |
| off | USB suspended |
| dim red, steady | no signal on the selected source |
| orange, fast blink | non-PCM stream (Dolby, DTS…): muted |
| **rate colour**, steady | audio is going to the host |
| rate colour, slow blink | signal present, but the host is not recording |
| rate colour, alternating with red | the host records at a different rate than the source: it receives silence |
| brief white flash every 2 s, over the rest | signal present, but the sound has stayed below −60 dBFS for 10 s (source paused or muted) |

Source sample rate colour (the rate delivered to the host: an ADC at 88.2 kHz, halved, shows green):

| Rate | Colour |
|---|---|
| 44.1 kHz | green |
| 48 kHz | blue |
| 88.2 kHz | cyan |
| 96 kHz | purple |
| other (unsupported) | yellow |

**Mode changes**: 1 long white flash = auto, 3 short white flashes = manual, then back to the normal display. The selected source is shown by the front panel LEDs.

If red and green are swapped, your LED expects R,G,B order: rebuild with `-DJBI_STATUS_LED_RGB_ORDER=ON`.

## Control port

The board is also a **USB serial port** (CDC ACM, no driver needed): `/dev/ttyACM0` on Linux, or the stable name `/dev/serial/by-id/usb-Microguy31_JukeBoxInput_<serial number>-if02`. The baud rate does not matter.

**Commands** are text lines; **replies and events** are JSON lines, each with an `event` field. The board only talks while the port is open (DTR set, as terminal programs do): on opening it sends `info` then `status`, then a `status` line at each change (at most every 100 ms).

| Command | Effect |
|---|---|
| `status` | current state (below) |
| `info` | firmware version, USB ID, serial number, audio format, rates, wired inputs |
| `stats` | uptime, overflows, buffer underruns, ADC re-framings, messages dropped |
| `select <input>` | selects `spdif1` … `spdif3`, `analog1` … `analog4` (or `1` … `7`); refused if the input is not wired, or has no signal in auto mode |
| `next` / `prev` | same as the Up / Down buttons |
| `mode auto` / `mode manual` | changes the mode |
| `levels on` / `levels off` | peak levels five times a second (`levels` events, dBFS, left and right) |
| `log on` / `log off` | debug messages (`log` events); on by default |
| `bootsel` | reboots into the USB drive used for flashing (no need for the BOOT button) |
| `help` | list of commands |

Replies: `{"event":"ok","cmd":"select"}`, or `{"event":"error","msg":"input off (auto mode)","detail":"spdif2"}`. A `status` line:

```json
{"event":"status","mode":"auto","source":"spdif1","rate":44100,"source_rate":44100,"pcm":true,"quiet":false,"present":["spdif1","analog1","analog2"],"host":{"recording":true,"rate":44100},"live":true,"presses":0}
```

| Field | Meaning |
|---|---|
| `mode` | `auto` or `manual` |
| `source` | selected input |
| `rate` | rate the computer must record at (0: no signal) |
| `source_rate` | rate received (88200 when the ADC is delivered at 44100) |
| `pcm` | `false`: non-PCM stream (muted) |
| `quiet` | very low sound for 10 s |
| `present` | inputs selectable in auto mode: S/PDIF inputs with a signal, analog inputs when the ADC has its clocks |
| `host` | whether the computer is recording, and at which rate |
| `live` | the sound reaches the computer |
| `presses` | count of front panel button actions: tells the computer that someone used the buttons |

Other events: `{"event":"levels","peak_db":[-6.0,-120.0]}`, `{"event":"log","msg":"[source] S/PDIF 2 allume"}`.

To try it: `python3 -m serial.tools.miniterm -e /dev/ttyACM0` (package `python3-serial`, quit with Ctrl+]), then type `help`.

**Service for the computer**: [`host/`](host/README.md) holds a Python service (systemd) that loads into CamillaDSP the profile of the selected source at the announced rate, handles MPD as one more source (starting playback switches back to MPD; an S/PDIF source switching on, the board's buttons or the web page take over and pause MPD), and provides a source selector for a web page.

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
| `-DJBI_SPDIF1_PIN=<gpio>` | 15 | S/PDIF input 1 (-1 = none) |
| `-DJBI_SPDIF2_PIN=<gpio>` | 14 | S/PDIF input 2 (-1 = none) |
| `-DJBI_SPDIF3_PIN=<gpio>` | 26 | S/PDIF input 3 (-1 = none) |
| `-DJBI_I2S_BCLK_PIN=<gpio>` | 27 | ADC BCLK |
| `-DJBI_I2S_LRCLK_PIN=<gpio>` | 28 | ADC LRCLK |
| `-DJBI_I2S_DATA_PIN=<gpio>` | 29 | ADC data |
| `-DJBI_BUTTON_UP_PIN=<gpio>` | 7 | Up push button to ground (-1 = none) |
| `-DJBI_BUTTON_DOWN_PIN=<gpio>` | 8 | Down push button to ground (-1 = none) |
| `-DJBI_SPDIF1_LED_PIN=<gpio>` … `SPDIF3_LED_PIN` | 6, 5, 4 | LEDs of S/PDIF inputs 1 to 3 (-1 = none) |
| `-DJBI_ANALOG1_PIN=<gpio>` … `ANALOG4_PIN` | 3, 2, 1, 0 | relays (and LEDs) of analog inputs 1 to 4 (-1 = input absent; input 1 then has no relay) |
| `-DJBI_RELAY_ACTIVE_LOW=ON` | OFF | relays switched on by a low level |
| `-DJBI_STATUS_LED_PIN=<gpio>` | 22 | WS2812 RGB status LED (-1 = none) |
| `-DJBI_STATUS_LED_BRIGHTNESS=<1..255>` | 32 | maximum LED brightness |
| `-DJBI_STATUS_LED_RGB_ORDER=ON` | OFF | LED in R,G,B order instead of G,R,B |
| `-DJBI_DEBUG_UART=ON` | OFF | debug messages also on UART0 (GP0 = TX, 115200 baud; analog input 4 is then disabled); they always go to the control port |
| `-DJBI_ADC_88K2_TO_44K1=OFF` | ON | ON: an ADC at 88.2 kHz is delivered at 44.1 kHz (halving filter) |
| `-DJBI_ADC_96K_TO_48K=ON` | OFF | ON: an ADC at 96 kHz is delivered at 48 kHz (halving filter) |

The halving filter coefficients (`src/halfband_coefs.h`) are generated by `tools/gen_halfband.py` (numpy and scipy), which is only needed to change the filter.

## Flashing

Hold the **BOOT** button while plugging the board in: an `RP2350` drive appears. Copy the `.uf2` file to it; the board reboots by itself.

From v5 on, the `bootsel` command on the control port does the same without the button (see *Control port*).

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

5. **Analog input**: press Up or Down until the LED of analog input 1 lights (or switch the S/PDIF sources off and wait 2 s). The RGB LED turns green with J1 on 22 (88.2 kHz delivered at 44.1 kHz), purple with J1 on 24 (96 kHz). Then record at that rate:

   ```bash
   arecord -D hw:JukeBoxInput -f S24_3LE -c 2 -r 44100 -d 10 adc.wav    # J1 on 22
   arecord -D hw:JukeBoxInput -f S24_3LE -c 2 -r 96000 -d 10 adc.wav    # J1 on 24
   ```

   To check the noise floor, short the ADC inputs to ground, record a few seconds and look at the RMS level (`sox adc.wav -n stats`).

6. **Several S/PDIF inputs**: switch a second S/PDIF source on. About half a second later the board moves to it, and its LED lights. Press Up or Down to go back.

7. **Manual mode and low sound**: press Up and Down together (3 short white flashes): nothing switches by itself any more, and Up / Down go through all seven inputs. Pause the source: after 10 s, the RGB LED gives a brief white flash every 2 s. Press Up and Down together again to go back to auto (1 long flash).

8. **Control port**: `python3 -m serial.tools.miniterm -e /dev/ttyACM0`, then type `status`, `select analog1`, `levels on`… The board answers with JSON lines. Press a button: a `status` line comes at once.

If something goes wrong, open the control port: the board reports (`log` events) S/PDIF lock, ADC clocks, sources switched on and off, mode and source changes, and the rate requested by the host; `stats` gives the counters (ADC re-framings, overflows, buffer underruns). With `-DJBI_DEBUG_UART=ON`, the same messages plus a summary every 5 s also go to UART0 (GP0 = TX, 115200 baud), for problems that happen before USB is up.

**Nicer name in `lsusb`**: `lsusb` shows the name from its USB ID database, i.e. "pid.codes Test PID". To show your own name, add a local udev hwdb entry:

```bash
sudo tee /etc/udev/hwdb.d/60-jukebox.hwdb <<'EOF'
usb:v1209p0001*
 ID_VENDOR_FROM_DATABASE=Microguy31
 ID_MODEL_FROM_DATABASE=JukeBox USB Audio Input
EOF
sudo systemd-hwdb update
```

## Troubleshooting the analog input

If the LED stays **dim red** in ADC mode, the RP2350 sees no I2S clocks.

**1. Pin probe firmware.** `jbi_pin_probe.uf2` (built with the main firmware) is a small diagnostic firmware: flash it, then run `cat /dev/ttyACM0` (or `screen /dev/ttyACM0`). Every second it prints the activity seen on GP27 (BCLK), GP28 (LRCLK, exact frequency), GP29 (data), GP15 / GP14 / GP26 (S/PDIF inputs 1 to 3) and GP7 / GP8 (buttons), and it lights the outputs GP6 to GP0 one at a time (LEDs and relays), to check their wiring. Its LED is green when LRCLK is present, red otherwise. Flash the audio firmware again afterwards.

**2. Multimeter checks on the ADC board** (DC, black probe on G):

| Where | Expected | If not |
|---|---|---|
| LM1117 tab (3.3 V digital supply) | 3.2 to 3.3 V | power problem: check the 78M05 bridge |
| 78M05 output (outer pin not wired to V+) | about V+ (4.4 to 5 V) | 78M05 not bridged: it needs ~7 V in |
| J2 pin M (MCLK) | about 1.6 V (a clock averages half of 3.3 V) | oscillator not running: check J1 and power |
| J2 pins B and LR | about 1.6 V | WM8782 not in master mode: S1 switch 1 on +, and WM8782 pin 20 must read 3.3 V |

**3. Checking S1 on the WM8782 pins**: with the chip text upright, pin 1 is at the dot (bottom left), pins 1 to 10 run along the bottom from left to right, pins 11 to 20 along the top from right to left. With the settings above: pin 20 (M/S) and pin 8 (FSAMPEN) at 3.3 V, pins 7 (IWL) and 9 (FORMAT) neither at 0 V nor at 3.3 V (switch in the middle: pin left floating). A switch that does not change its pin is probably badly soldered: it happened on the author's board.

## USB identity

`1209:0001` is the **test** ID from [pid.codes](https://pid.codes), free for private use and development. A dedicated PID (1209:2A0D) has been requested from pid.codes.

The USB serial number is the unique flash ID: it differs from board to board (handy for udev rules). The product name `JukeBoxInput` gives Linux a stable ALSA card name, `hw:JukeBoxInput`.

From v5 on, the board is a composite device: the sound card (interfaces 0 and 1) and the control port (interfaces 2 and 3, `JukeBoxInput control`). If ModemManager is installed, install `host/70-jukeboxinput.rules` so that it leaves the port alone.

## Version history

| Version | Firmware | What changed |
|---|---|---|
| v5 | 0.5.0 | USB control port (serial, JSON): state, source and mode selection, levels, debug messages over USB, reboot for flashing; service for the computer (CamillaDSP profile per source, MPD as a source, web page selector) |
| v4 | 0.4.0 | 3 S/PDIF inputs, 4 analog inputs with relays, Up / Down buttons, auto / manual modes, front panel LEDs, low sound warning; ADC moved to GP27–29 |
| v3 | 0.3.0 | ADC at 88.2 kHz delivered at 44.1 kHz (halving filter) |
| v2 | 0.2.0 | analog input (WM8782 I2S ADC), "ADC forced" switch |
| v1 | 0.1.0 | S/PDIF input to USB sound card, RGB status LED |

## License and credits

- This project is licensed under **GPL-3.0** (see `LICENSE`).
- `src/uac1_capture.c`, the USB descriptor layout and the I2S receiver PIO program (`src/i2s_rx_slave.pio`) are derived from **DSPi** by WeebLabs (GPL-3.0-or-later).
- S/PDIF decoding uses **pico_spdif_rx** by Elehobica (BSD-2-Clause), as a submodule in `lib/pico_spdif_rx` (v0.9.4).
- The LED PIO program (`src/ws2812.pio`) comes from Raspberry Pi's **pico-examples** (BSD-3-Clause).
