# Using the receiver, and testing a video source with it

This guide covers the Waveshare ESP32-C5-Touch-LCD-2.8 build of FPV_Eye
(developed as FPV_Intercept):
how to flash it, how to drive it, and how to use it as the sensor that says
whether an analog video source is sending what it should. The source can be
the Anubis test rig's analog video mode or any 5.8 GHz FM video transmitter.

Written 1 Dec 2026. What was measured and what was not is marked throughout,
and collected in [Not checked](#not-checked).

## Quick start: test a transmitter now

Put the receiver beside the transmitter, find its port (`ls /dev/cu.usbmodem*`
on a Mac; the board's USB serial number is its MAC address) and run, from this
folder:

```sh
~/.espressif/python_env/idf5.5_py3.15_env/bin/python tools/fpv_txtest.py \
  /dev/cu.usbmodemXXXX --freq 5780 --seconds 20 --wait-rf 30 --out /tmp/txtest
```

- **Give the transmitter's own channel frequency**: 5780 for a camera on F3,
  5800 for the Anubis test rig on 5800. Builds from 1 Dec 2026, 15:30 on listen
  1 MHz above the number given; builds before that listened 2 MHz below it and
  needed the rig's frequency plus 2, and a camera's plus 3. `STATUS` shows
  which: a `lo=` field is there on the new builds only. The tool puts the
  receiver back as it found it when it ends; `--stay` leaves it on the
  frequency.
- What the rig's video measured on 1 Dec 2026, and what has to change in it:
  `tests/acceptance/video-receiver/README.md` in RetiaLLC/Anubis, and the
  reports in `validation/txtest-2026-12-01/`.

- Start the transmitter after the tool says it is waiting, or have it on
  already. `--freq` is the video carrier in MHz.
- It prints a row every half second, a line for each change of carrier or
  lock, then `PASS` / `WARN` / `FAIL` lines and `RESULT PASS` or `RESULT FAIL`.
  Exit code 0, 1 on a FAIL, 2 when the board did not answer.
- A program reads `summary.json` in the output folder: `result`, and `checks`
  with one entry per line. `report.txt` is the same as text, `sig.csv` every
  report, `scope-wave.svg` and `scope-raster.png` what the decoder was given,
  `picture.png` the decoded picture when there was one.
- Only one program can hold the port. Close serial monitors first. The tools
  open the port without restarting the receiver; a serial monitor may restart
  it, and that can hang it: see [When the board does not start](#when-the-board-does-not-start).
- What each number means: [The SIG line](#the-sig-line). What a source has to
  send: [What the decoder needs from a source](#what-the-decoder-needs-from-a-source).

## What it is

- A receiver for analog 5.8 GHz FM video that uses the ESP32-C5's own radio.
  It shows a grey picture on the board's screen and answers commands on USB.
- **Receive only.** It sends nothing on any radio.
- **Grey only.** Colour is not decoded.
- **128 samples a line**, 288 rows for PAL and 240 for NTSC. Both fields land
  on the same rows.
- **Not gapless.** It captures 8192 samples (410 us, 6.4 lines) at 20 million
  samples a second, works on them, then captures again. About 70 % of the time
  is captured; the rest is lost and counted.
- A test instrument, not a flight receiver. Levels are in dB below the
  converter's full scale (dBFS), not in dBm.

## What you need

- A Waveshare ESP32-C5-Touch-LCD-2.8 on USB-C.
- ESP-IDF 5.5.1 on the computer, to build and flash.
- Python 3 with pyserial for the tools. ESP-IDF's own Python has it:
  `~/.espressif/python_env/idf5.5_py3.15_env/bin/python`.
- A video source on a known frequency.

## Flashing a Touch-LCD-2.8

### Know which board you are flashing

Several of these boards look the same and some run other firmware.

- The USB serial number is the board's MAC address:

  ```sh
  ioreg -r -c IOUSBHostDevice -l -w 0 | grep '"USB Serial Number"'
  ```

- On a Mac the port name comes from the USB socket, not from the board:
  location `0x01111000` is `/dev/cu.usbmodem111101`. Move a board to another
  socket and its port name changes. Put another board in the same socket and
  it gets the old name.
- The chip revision can be read over JTAG without resetting the board. With
  two boards attached, name the one you mean by its serial number:

  ```sh
  O=~/.espressif/tools/openocd-esp32/v0.12.0-esp32-20250707/openocd-esp32
  "$O/bin/openocd" -s "$O/share/openocd/scripts" -f board/esp32c5-builtin.cfg \
    -c "adapter serial 10:BD:A3:F7:98:10" -c init -c "mdw 0x600B4844 3" -c shutdown
  ```

  In the third word, bits 3..0 are the minor revision and bits 5..4 the major.
  `21500312` is revision 1.2. All four boards flashed so far were 1.2.

### Build

The pinned SDK (ESP-IDF commit `25fe69f9`, see the README) is the one the
radio code was validated on. It was not on the Mac, so the boards run a
**test build** made with ESP-IDF 5.5.1:

```sh
. ~/esp/esp-idf/export.sh
R=$PWD
idf.py -B "$R/build-touch28-idf551" -DIDF_TARGET=esp32c5 \
  "-DSDKCONFIG=$R/build-touch28-idf551/sdkconfig" \
  '-DSDKCONFIG_DEFAULTS=sdkconfig.defaults.esp32c5;sdkconfig.defaults.waveshare;sdkconfig.defaults.touch28' build
```

### Flash

```sh
cd build-touch28-idf551
python -m esptool --chip esp32c5 -p /dev/cu.usbmodemXXXX -b 460800 \
  --before default_reset --after watchdog_reset --no-stub write_flash "@flash_args"
```

It writes the bootloader at 0x2000, the partition table at 0x8000 and the
receiver at 0x10000, and checks a hash of each. The receiver then starts by
itself and begins to scan.

Without building: the same image, built on 1 Dec 2026, is in
`firmware/touch-lcd-2.8/` with its checksums in `manifest.json`. Run the same
command from that folder.

**End with `--after watchdog_reset`, not `hard_reset`.** `hard_reset` restarts
the processor through the USB unit and leaves the radio as it was. The
watchdog reset restarts the whole chip. On a board that already runs the
receiver, the cleanest way in is the receiver's own `DFU` command, which stops
the capture first: send `DFU`, wait two seconds, then flash with
`--before no_reset --after watchdog_reset`.

### When the board does not start

Seen twice on 1 Dec 2026 on board `10:BD:A3:F7:98:10`: the port shows only

```text
ESP-ROM:esp32c5-eco3-20250704
rst:0x7 (TG0_WDT_HPSYS),boot:0x70 (SPI_FAST_FLASH_BOOT)
Core0 Saved PC:0x4003abb0
```

twice a second, for ever. The flash was intact both times (`verify_flash`
passed). The board had been restarted through the USB unit while the receiver
was capturing, by a program that opened the port. That restart does not reset
the radio: the capture engine's control register still read as running
(`0x80042000`) afterwards, and the boot ROM then never gets as far as loading
the firmware. Which part of the radio's state stops it is not established.

To get it out, from the computer:

```sh
python -m esptool --chip esp32c5 -p /dev/cu.usbmodemXXXX --before default_reset --after watchdog_reset --no-stub read_mac
```

or press the board's reset button, or unplug it. Not enough: `--after
hard_reset`, writing the image again, a reset command to the flash chip, or
clearing the capture engine's register by hand.

To keep out of it:

- Open the port the way `tools/fpv_scan.py` does: DTR and RTS both on before
  the port opens, then RTS off, then DTR off. With RTS on and DTR off the USB
  unit restarts the chip. `fpv_scan.py`, `fpv_txtest.py` and `board_talk.py`
  do this since 1 Dec 2026, 14:40. A serial monitor may not.
- Flash as above, with the watchdog reset.

### After flashing

```sh
~/.espressif/python_env/idf5.5_py3.15_env/bin/python tools/fpv_scan.py /dev/cu.usbmodemXXXX --test
```

The first line should read
`BOARD ESP32-C5-Touch-LCD-2.8 expander=1 touch=0 ...`. `touch=0` in the first
reply after a start is normal: the first touch poll has not finished. A later
`BOARD` reads `touch=1`.

Two things to know about the USB port:

- The tools open the port without restarting the board, so settings such as
  the frequency and `MON` stay as the last program left them. Each tool sets
  what it needs.
- One program can hold the port at a time. Close serial monitors first.

## The screen and touch

The picture is 320 by 240, landscape. A bar at the top shows the frequency and
the RF level. A bar at the foot shows the video state and the card state, or
the latest notice for three seconds. Without a picture the bars always show
and the empty area lists the gestures.

| Where | Tap | Hold about 1.3 s |
|---|---|---|
| Left third | Previous channel | Scanning on or off |
| Right third | Next channel | |
| Middle third | Status bars on or off | Turn the picture half a turn (kept across restarts) |
| BOOT button | Save one picture to the card | Periodic pictures on or off |

At power-up the receiver scans its channel table and stops on a channel that
holds line and field lock.

## Serial commands

115200 baud, one command a line. Replies are lines of text.

| Command | What it does |
|---|---|
| `STATUS` | One `FPV mhz=...` line: frequency, norm, lock, level, capture share, timings, memory. Also printed every 2 s |
| `BOARD` | Board name, whether the IO expander and the touch chip answered, last touch |
| `FREQ 5800` | Receive a transmitter on that channel frequency, 4792 to 5990 MHz. The receiver's own frequency goes 1 MHz above it (`lo=` in `STATUS`). Stops the scan |
| `OFFSET 1` | Where the receiver listens against the number given, -5 to 5 MHz. 1 at every start; -2 is what builds before 1 Dec 2026, 15:30 did |
| `SCAN` / `STOP` | Start the channel search / stay on the current frequency |
| `NEXT` / `PREV` | Step through the channel table |
| `NORM 0` / `1` / `2` | Automatic / PAL / NTSC |
| `GAIN 50` | Fixed receiver gain code. Not in dB. 50 at power-up |
| `SIG` | One signal report. With `MON` off it gathers for half a second first. See [The SIG line](#the-sig-line) |
| `MON ON` / `MON 500` / `MON OFF` | A `SIG` line every period (100 to 10000 ms, 1000 at power-up) and an `EVT` line at each change of carrier or lock |
| `SCOPE` | Send what the decoder was given for one block: raw samples and frequency bins. See [SCOPE](#scope-the-raw-signal) |
| `SCOPE 64` | The same for up to 64 blocks in a row, frequency bins only |
| `SCOPE RF` / `SCOPE 64 LOCK` | Wait for a carrier, or for line lock, then capture. `SCOPE OFF` stops waiting |
| `GRAB` | Send the picture as it stands: a line `GRAB width height MHz norm valid synthetic stale_rows bytes crc32`, then the bytes |
| `TEST ON` / `TEST OFF` | Labelled synthetic grey bars in place of the received picture |
| `FLIP` / `BARS` | Turn the picture half a turn / status bars on or off |
| `LCDHZ 15` | Screen refresh target, 1 to 20 a second |
| `HOT 0` / `HOT 1` | Which copy of the discriminator runs. Same arithmetic |
| `SNAP`, `REC LIVE`, `REC LOG`, `REC EVERY 30`, `REC OFF`, `SDSTATUS`, `SDVERIFY` | Pictures to the SD card. See [SD-LOGGING.md](SD-LOGGING.md) |
| `CONSOLE` / `TV` | Leave the receiver for the upstream diagnostic console / come back |
| `DFU` | Restart into the ROM downloader |

`SIG`, `MON` and `SCOPE` are new on 1 Dec 2026. They were built with ESP-IDF
5.5.1 and run on the board with MAC ending 98:10.

The numbers restart at every retune. While the receiver scans it retunes
about twice a second, so use `STOP` and `FREQ` before `SIG` or `MON`.

## Tools on the computer

Run them with a Python that has pyserial:
`~/.espressif/python_env/idf5.5_py3.15_env/bin/python`.

### `tools/fpv_txtest.py`: test a video source

```sh
python tools/fpv_txtest.py PORT --freq 5800 [--seconds 15] [--norm auto|pal|ntsc]
       [--gain auto|N] [--period 500] [--out DIR] [--reference FILE]
       [--no-scope] [--wait-rf SECONDS]
```

- It tunes the receiver (`STOP`, `NORM`, `GAIN`, `FREQ`), turns `MON` on, and
  for `--seconds` prints one row per `SIG` report and every `EVT` line.
- `--gain auto`, the default, steps `GAIN` down from 50 while `clip_pm` is
  above 10, and says what it chose.
- It fetches `SCOPE` (one block) and `SCOPE 64` and writes:
  - `scope-wave.svg`: frequency against time for one 410 us block, with the
    decoder's sync-tip and blanking levels and the +-5 MHz limits drawn in.
  - `scope-raster.png`: the 64 blocks folded at the line period. One row per
    line, sync and blanking included, lost samples in blue.
  - `scope-1.bin` and `scope-64.bin`: the header line and the bytes as sent.
- With field lock it sends `GRAB` and writes `picture.png` and `picture.pgm`.
  With `--reference FILE` (a PGM, or any image if Pillow is installed) it
  prints how well the picture matches and by how much it is shifted.
- It writes `sig.csv`, `events.log` and `report.txt`. The report has a PASS,
  WARN or FAIL line each for carrier, level, line lock, line period, sync
  width, frequency range, vertical sync, picture levels and picture.
- Exit code 0 without a FAIL, else 1.
- It needs only pyserial.

### `tools/fpv_scan.py`: find a signal, fetch pictures

```sh
python tools/fpv_scan.py PORT [--dwell S] [--out DIR] [--freq MHZ ...] [--grab-all]
       [--test] [--settle S] [--pictures N] [--watch S]
```

It steps through the channel table (or the `--freq` list), prints level and
lock for each, and fetches a picture from every channel that locked.
`--test` fetches the built-in bars first, which proves the USB path.
`--watch 600` lets the board scan by itself and fetches pictures at the first
lock. Pictures are saved as raw PGM and as a 640 by 480 PNG.

Its `Board` class (`status`, `grab`, `scope`) can be imported by other scripts.

### `tools/board_talk.py`: type commands

```sh
python tools/board_talk.py PORT --listen 3 --gap 1.2 STOP "FREQ 5800" SIG
```

Sends each command and prints what comes back. It opens the port without
restarting the board. A board that has just been plugged in listens only once
it has printed its `FPV prototype` line.

## Testing a video source

### Procedure

1. Know the source's frequency. Start the source.
2. Run the test:

   ```sh
   python tools/fpv_txtest.py /dev/cu.usbmodemXXXX --freq 5800 --seconds 15 --out runs/try1
   ```

   By hand it is `STOP`, `FREQ 5800`, `MON 500`, then read the lines.
3. Read the report from the top. Each stage needs the one before it:

   | Stage | Fields | Good |
   |---|---|---|
   | Carrier | `present_pm`, `bursts`, `on_ms`, `off_ms` | 1000, 0 |
   | Level | `peak_db10`, `clip_pm` | `clip_pm` 0 |
   | Line lock | `hlock`, `locks`, `losses`, `held_ms`, `sync_pm` | locked, `losses` 0, `sync_pm` above about 950 |
   | Line timing | `line_ns`, `line_clamp`, `hsync_ns`, `jitter_ns` | 64000 or 63556, 0, about 4700, small |
   | Frequency range | `tip_khz`, `blank_khz`, `f_lo_khz`, `f_hi_khz`, `edge_pm` | inside +-5000 with room, `edge_pm` 0 |
   | Field lock | `vlock`, `fields`, `vs_first`, `vs_second`, `vs_reject` | locked, `fields` counting, `vs_reject` 0 |
   | Picture levels | `black_ire`, `white_ire`, `over_pm`, `under_pm` | about 0 and 100, 0, 0 |
   | Picture | `GRAB`, compared with what was sent | the picture |

4. When a stage fails, fetch a `SCOPE` and look at the signal itself.
   `SCOPE RF` and `SCOPE LOCK` catch a source that comes and goes.
5. Change one thing on the source and run again. Keep each run's folder.

Monitoring takes capture time only while `SIG` or `MON` is in use. The cost is
estimated at under 2 %. It has not been measured.

### The SIG line

One line of `name=value` pairs. A group of fields appears only when it has
something to say, as marked.

All frequencies are in kHz from the receiver's own frequency, which is 1 MHz
above the `FREQ` number (`lo=` in `STATUS`). So with `FREQ 5800` a reading of
-1000 is 5800.000 MHz.

**Always present**

| Field | Unit | Meaning | Good | When it is not |
|---|---|---|---|---|
| `t_ms` | ms | Board's clock at the report | | |
| `dt_ms` | ms | Time the report covers | The `MON` period | Longer after a `GRAB` or `SCOPE`: reports wait for those |
| `mhz`, `gain` | | What the receiver is set to | | |
| `rf_db10` | 0.1 dBFS | Smoothed level, as in `STATUS`. Slow: it falls about 5 dB a second after a signal goes | Well above the floor (about -57 at gain 50) | At the floor: nothing on this frequency |
| `peak_db10` | 0.1 dBFS | Strongest single block in the period, from 32 samples. Good to about 1 dB | -30 to -6 | Near 0: too strong, see `clip_pm` |
| `clip_pm` | per 1000 | Samples at the converter's limit while a carrier was there | 0 | Above 0: lower `GAIN`, move apart, or lower the source's power |
| `present_pm` | per 1000 | Share of blocks with a carrier above about -40 dBFS | 1000 | Less: the carrier comes and goes |
| `bursts` | count | Times the carrier came on in the period | 0 (1 in the first report) | Counting: the source sends in bursts or drops out |
| `on_ms` | ms | Carrier on now: for how long. Off now: how long the last burst was | Grows without end | Short: bursts |
| `off_ms` | ms | Carrier on now: how long the last gap was. Off now: how long it has been off | 0 | |
| `hlock`, `vlock` | 0/1 | Line lock, field lock, at the moment of the report | 1, 1 | |
| `norm` | | 1 PAL, 2 NTSC, 0 without line lock | What the source sends | |
| `pol` | | `L`: sync tip is the lowest frequency. `H`: the highest. `-`: no lock | Either decodes | It says which way the source modulates |
| `locks` | count | Times line lock was found in the period | 0 once locked | Counting with `losses`: the lock flaps |
| `losses` | count | Times line lock was lost | 0 | |
| `held_ms` | ms | Age of the lock, or how long the last one held | Grows without end | |
| `sync_pm` | per 1000 | Lines whose sync pulse was measured. The rest were coasted over | Above about 950. A clean synthetic signal reads 968 to 976 | Low: sync pulses missing, too short, or away from where they are due |

**With line lock**

| Field | Unit | Meaning | Good | When it is not |
|---|---|---|---|---|
| `line_ns` | ns | Line period as tracked | 64000 PAL, 63556 NTSC | The source's line clock is off |
| `line_ppm` | ppm | The same, from nominal. The receiver's own crystal is in this too | Within a few tens | |
| `line_clamp` | 0/1 | The tracker is at its limit of 0.5 % | 0 | 1: the true period is further off than `line_ns` says |
| `tip_khz` | kHz | Frequency of the sync tip | | |
| `blank_khz` | kHz | Frequency of blanking | | |
| `depth_khz` | kHz | Sync tip to blanking. White is about 2.3 times this beyond blanking | The same from report to report | Jumping about: the levels are not being read properly, often folding |
| `hsync_ns` | ns | Mean width of line sync pulses. Only pulses of 3.4 to 6.0 us are counted | About 4700 | The source's sync width |
| `jitter_ns` | ns rms | How much the time from one line sync to the next varies | A clean synthetic signal reads about 26 | Hundreds: line starts are uneven |
| `hs`, `eq`, `broad`, `odd` | count | Pulses seen in the blocks looked at (one block in 16): line sync, equalising (1.6 to 3.4 us), broad (20 to 32 us), other | `hs` far above the rest, `odd` 0. Clean PAL in 0.9 s: 606, 18, 10, 0 | `odd` high: the picture dips to sync level, or the signal folds. `broad` 0: no vertical sync seen |
| `fields` | count | Vertical syncs taken. Some fall in capture gaps | 30 to 45 a second | 0: no field lock |
| `vs_first`, `vs_second` | count | Which field each sync started | Both counting: interlaced | One stays 0: every field starts the same way |
| `vs_reject` | count | Vertical syncs that came at the wrong line count and were passed over | 0 | Counting: fields are not 312.5 or 262.5 lines |
| `vs_resync` | count | Times the line count was moved to a sync that disagreed twice by the same amount | 0 | The picture jumped |
| `prog_lines` | lines | Lines in a field of a source that is not interlaced; 0 for an interlaced one. Builds from 1 Dec 2026, 13:00 on | 0 for a camera; 312 or 262 for a simple generator | Any other number: the source's field has that many lines |

**When any block was looked at**

| Field | Unit | Meaning | Good | When it is not |
|---|---|---|---|---|
| `f_lo_khz`, `f_mid_khz`, `f_hi_khz` | kHz | The 1 %, 50 % and 99 % points of the frequency, in steps of 78 kHz | Inside +-5000 with room on both sides | At +-4600 or beyond on either side: the swing does not fit |
| `edge_pm` | per 1000 | Share of the signal beyond about +-4.5 MHz | 0 | Above 0: it is folding over. See [What the decoder needs](#what-the-decoder-needs-from-a-source) |

Without a carrier these fields describe noise and mean nothing.

**With field lock and picture lines decoded**

| Field | Unit | Meaning | Good | When it is not |
|---|---|---|---|---|
| `black_ire` | IRE | Darkest 1 % of the picture. 0 is blanking, 100 is white | 0 to 8 | Well below 0: picture dips under blanking |
| `white_ire` | IRE | Brightest 1 % | About 100 for a picture with white in it | Above 110: picture too large against the sync. 127 is the top of the scale |
| `mean_ire` | IRE | Mean of the picture | | |
| `over_pm` | per 1000 | Picture samples at the top of the scale | 0 | Clipped white |
| `under_pm` | per 1000 | Picture samples well below blanking | 0 | White folded round to black, or the picture is upside down in level |

A clean signal, from the host test's synthetic PAL (1 Dec 2026):

```
SIG t_ms=1801 dt_ms=900 mhz=5800 gain=50 rf_db10=-100 peak_db10=-70 clip_pm=0 present_pm=1000 bursts=0 on_ms=1801 off_ms=0 hlock=1 vlock=1 norm=1 pol=L locks=0 losses=0 held_ms=1799 sync_pm=968 line_ns=63998 line_ppm=-28 line_clamp=0 tip_khz=-18 blank_khz=1188 depth_khz=1206 hsync_ns=4693 jitter_ns=26 hs=606 eq=18 broad=10 odd=0 f_lo_khz=-39 f_mid_khz=1992 f_hi_khz=4023 edge_pm=0 fields=38 vs_first=17 vs_second=21 vs_reject=0 vs_resync=0 black_ire=1 white_ire=100 mean_ire=49 over_pm=0 under_pm=0
```

A source that is not right, off the air at 5800 MHz on 1 Dec 2026, gain 50:

```
SIG t_ms=10257 dt_ms=1000 mhz=5800 gain=50 rf_db10=-18 peak_db10=-1 clip_pm=536 present_pm=1000 bursts=0 on_ms=9001 off_ms=0 hlock=1 vlock=1 norm=1 pol=L locks=5 losses=4 held_ms=2 sync_pm=266 line_ns=64000 line_ppm=0 line_clamp=0 tip_khz=-1243 blank_khz=2501 depth_khz=3744 hsync_ns=4491 jitter_ns=439 hs=173 eq=282 broad=14 odd=396 f_lo_khz=-4648 f_mid_khz=273 f_hi_khz=4179 edge_pm=33 fields=5 vs_first=0 vs_second=5 vs_reject=56 vs_resync=0 black_ire=-41 white_ire=127 mean_ire=7 over_pm=52 under_pm=500
```

Read from the top: the carrier is steady, but over half the samples clip
(`clip_pm=536`). The lock was found five times and lost four times in one
second. The frequency fills the whole window (`f_lo` -4648, `f_hi` 4179,
`edge_pm` 33). Half the picture is below black. Vertical syncs are passed over
56 times. The first thing to change is the level, because nothing below it can
be trusted while the receiver clips. Why this source behaves so was not
established when this was written.

### The EVT lines

With `MON` on, each change is one line, timed by the board's clock:

| Line | Meaning |
|---|---|
| `EVT t_ms=N RF_ON off_ms=M` | A carrier appeared. It had been away for M ms |
| `EVT t_ms=N RF_OFF on_ms=M` | The carrier went. It had been there for M ms |
| `EVT t_ms=N HLOCK norm=1 pol=L rf_on_ms=M` | Line lock, M ms after the carrier appeared |
| `EVT t_ms=N VLOCK hlock_ms=M` | First vertical sync, M ms after line lock |
| `EVT t_ms=N UNLOCK held_ms=M` | Lock lost after M ms |
| `EVT t_ms=N VREJECT claimed=L ahead=A since=S` | A vertical sync was passed over. It claimed line L, which is A lines ahead of the receiver's count (modulo 625 or 525), S lines after the last one taken. A of 1 or 2, or of 311 to 314: the sync before it was placed a line late or on the wrong field, which is a broad pulse read as not broad. Many in a row with A stepping: a burst of interference |
| `EVT t_ms=N VRESYNC line=L ahead=A` | The count was moved, after two syncs running disagreed by the same A |
| `EVT skipped=K` | More than 24 changes in one period. K were not printed |

A flapping lock looks like this (1 Dec 2026, same source as above):

```
EVT t_ms=8752 HLOCK norm=1 pol=L rf_on_ms=7496
EVT t_ms=8753 VLOCK hlock_ms=1
EVT t_ms=8803 UNLOCK held_ms=50
```

The carrier is judged once per capture block, about every 0.6 ms, from 32 of
its samples. A dropout shorter than that can pass unseen. Right after a start
or a retune the first `RF_ON` reads `off_ms=0`.

### SCOPE: the raw signal

`SCOPE` sends what the decoder was given, so a source can be looked at before
the decoder has made anything of it.

```
SCOPE [n] [NOW|RF|LOCK]        n is 1 to 64, 1 if left out
SCOPE OFF                      stop waiting
```

- `NOW`, the default, takes the next block.
- `RF` waits for a carrier on two blocks in a row and starts with the second.
- `LOCK` waits for line lock.

The board answers `SCOPE ARMED NOW` (or `RF`, `LOCK`) at once. When the capture
is done it sends one header line and then the bytes. Errors: `SCOPE ERROR busy`
(a picture or capture is still leaving), `memory`, `retuned` (the frequency
changed during the capture).

Measured on 1 Dec 2026: one block arrives in about 0.35 s, 64 blocks in about
2.2 s. `SIG` reports wait while the bytes leave.

**Header**

```
SCOPE 1 8192 2048 5800 50 1 0 0 0 -1 911 2624 20989487 -66196362358 79 36864 3b8b52a1
```

| Position | Name | Meaning |
|---|---|---|
| 1 | blocks | Blocks in the capture |
| 2 | words | Samples in a block: 8192 |
| 3 | bins | Frequency bins in a block: 2048 |
| 4 | mhz | The `FREQ` number |
| 5 | gain | The `GAIN` number |
| 6 | qs | Which six bits of each sample the discriminator looked at, 0 to 4. Higher for a stronger signal |
| 7, 8 | hlock, vlock | Lock after the last block |
| 9 | norm | 1 PAL, 2 NTSC, 0 without line lock |
| 10 | pol | -1: sync tip at the lowest true frequency (`pol=L`). +1: the highest. 0 before any lock |
| 11, 12 | tip16, blank16 | The decoder's sync-tip and blanking levels, in sixteenths of a bin unit, times pol. In kHz: -pol x value x 625 / 512 |
| 13 | T16 | Line period in 1/65536 bin. 20971520 is 64 us. In ns: T16 x 200 / 65536 |
| 14 | pred16 | Where the decoder expects the next sync edge, in 1/65536 bin from the start of the last block. Earlier edges are whole line periods before it. Only meaningful with hlock 1 |
| 15 | lineno | The line number the decoder had reached. Only meaningful with vlock 1 |
| 16 | bytes | Bytes that follow |
| 17 | crc32 | CRC-32 of those bytes, as zlib computes it |

**Bytes, one block** (36864): 8192 little-endian 32-bit words, then 2048
little-endian signed 16-bit bins.

- In a word, I is bits 0 to 9 and Q is bits 10 to 19, both signed. The upper
  bits are not part of the sample. The device has Q turned: negate it to get
  the usual sense, in which a positive frequency is above the receiver's own.
- The samples are at 20 million a second, so a block is 409.6 us.

**Bytes, several blocks** (4100 each): for every block a little-endian
unsigned 32-bit count of the samples lost before it, then its 2048 bins. Block
k starts 8192 + lost(k) samples after block k-1 started. The first block's
count can be ignored. The raw samples are not sent.

**A bin** covers four samples, 0.2 us. Its value is the mean phase step per
sample, and one unit is 19.53125 kHz with the sign turned:

```
true frequency in kHz, from the receiver's own = -bin x 19.53125
```

Bins run from -256 to 254, which is the +-5 MHz the decoder can tell apart.
The raw samples can be turned into frequency on the computer with a wider
range, +-10 MHz, which shows a swing that the bins fold.

Reading a one-block capture in Python:

```python
import math, struct
raw = open('scope-1.bin', 'rb').read()
header, data = raw.split(b'\n', 1)
words = struct.unpack('<8192I', data[:32768])
bins = struct.unpack('<2048h', data[32768:])
def signed(v): return v - 1024 if v & 512 else v
iq = [complex(signed(w & 1023), -signed((w >> 10) & 1023)) for w in words]
mhz = [math.atan2((b * a.conjugate()).imag, (b * a.conjugate()).real) * 20 / (2 * math.pi)
       for a, b in zip(iq, iq[1:])]            # frequency, sample by sample
khz_bins = [-b * 19.53125 for b in bins]       # what the decoder saw
```

### What the decoder needs from a source

Taken from the decoder's code (`main/families/c5_c6_c61/demod_dsp.h`). These
are its limits, not a broadcast standard.

| What | Needed | Why |
|---|---|---|
| Line period, to be found | 62.8 to 64.6 us between sync pulses, at least three such pairs inside one 410 us block | The search looks for sync-length pulses one line apart. A mean under 63.78 us is taken as NTSC |
| Line period, once found | Within 0.5 % of 64.000 us (PAL) or 63.556 us (NTSC) | The tracker goes no further. `line_clamp=1` says it is at the limit |
| Sync pulse, to be found | 3.4 to 6.0 us | Other widths are not taken as line sync |
| Sync pulse, once found | At least 1.6 us | Shorter is not seen |
| Where a sync edge may fall | Within 0.6 us of where the last lines say it is due | A line that starts later or earlier than that is missed and coasted over. The tracker moves a quarter of the error each line |
| Missed lines | Fewer than 49 in a row | At 49, about 3 ms, the lock is dropped and the search starts again |
| Sync tip to blanking | At least about 0.31 MHz | Below that the search does not call it video |
| Back porch | At blanking level from 8.0 to 9.2 us after the sync edge | The blanking level is read there |
| Picture | 10.5 to 62.5 us after the sync edge (PAL), 9.4 to 62.0 us (NTSC) | That part becomes the 128 samples |
| Whole swing | Inside 10 MHz: 5 MHz either side of the receiver's own frequency, which is 1 MHz above the `FREQ` number | Beyond that the frequency folds over to the other side. White then reads as blacker than black |
| Vertical sync | A broad pulse: low for at least 70 % of the time from 2 to 25 us after a line start, or after the half-line | Looked for at both places on every line. At least 100 lines must pass between two |
| Field length | 312.5 lines (PAL) or 262.5 (NTSC), interlaced; or equal fields of 300 to 320 lines (PAL timing) or 250 to 270 (NTSC timing) | A vertical sync that disagrees with the line count is passed over, unless it disagrees by the same amount twice running. Equal fields that are not interlaced are followed once two vertical syncs of the same field came a whole number of such fields apart, three times running with the same length: `prog_lines` then gives the length. That takes a few fields, and until then `vs_reject` counts. A build without `prog_lines` in its `SIG` line never follows them: `vs_reject` counts up and the picture rolls |
| Unbroken signal | Roughly 100 ms for a picture (estimated) | Finding the lines takes a block or more, the first vertical sync up to a field, and the picture a field after that. While searching the decoder tries one block in four |
| Level | `clip_pm` 0 | A clipped signal has its phase bent. Lower `GAIN` until it reads 0 |

Choosing `FREQ`: the decoder works on whatever falls inside its 10 MHz. Put
the swing in the middle of it. If `f_lo_khz` and `f_hi_khz` are not about the
same distance inside +-5000, move `FREQ` by the difference. A swing wider than
about 9 MHz from sync tip to white cannot be made to fit.

The fold was reproduced in the host test on 1 Dec 2026. A synthetic source
with too much swing for the window reads `under_pm=250` and `edge_pm=91`, and
its white comes out black. That is the fault seen on 30 Nov 2026 at 5780 MHz,
where white on-screen text came out black at every gain. The model explains
it. On the real transmitter it is not yet confirmed.

### A real camera transmitter against these numbers

Measured on 1 Dec 2026, about 15:25 CET: a drone's analog camera transmitter
on channel F3 (5780 MHz), a few metres from receiver board
`10:BD:A3:F7:98:10`, gain on auto (it took 22). The receiver's own frequency
was 5781 MHz (`--freq 5783` on the build of that hour).

| | Read |
|---|---|
| Standard | PAL, interlaced: both kinds of field, `prog_lines=0` |
| Line period, sync pulse, jitter | 64.000 us, 4.74 us, 19 ns |
| Sync tip | The lowest frequency (`pol=L`), 1.05 MHz below blanking |
| Blanking | Within 0.1 MHz of the channel's number (5780.07 MHz) |
| White | About 2.4 MHz above blanking; the picture read black 1 IRE, white 108 IRE, with its text overlay brighter than that |
| Vertical sync | 543 fields taken in 20 s, none passed over |
| Line lock | Lost 3 times in 20 s |
| Result | PASS (`validation/txtest-2026-12-01/camera2-5783`) |

So a camera's swing is about 3.5 MHz and lies mostly above its channel number.
That is why the receiver now listens 1 MHz above the number given: the swing
then runs from -2.0 to +1.5 MHz. With the receiver 2 MHz below the number, as
ESPsoup has it, white stood at +4.5 MHz and everything brighter folded over:
bright areas speckled, and white text came out black, as seen on 30 Nov.

The same transmitter one channel up (5785, where the search had stopped):
line and vertical lock, but 13 % of the picture clipped and the bright areas
speckled (`camera1-5785`). A channel 5 MHz off still locks; its picture is
folded. The search now stops only where fewer than one picture point in ten
lies far below black or far above white. That rule has not met a signal yet.

### The Anubis test rig against these numbers

The rig is a second board of the same kind that sends a still picture as
analog video (RetiaLLC/Anubis, `tests/acceptance/rig`). Measured on 1 Dec 2026,
receiver board `10:BD:A3:F7:98:10`, tool `tools/fpv_txtest.py --freq 5802` on the builds that listened 2 MHz below the number given (now it would be `--freq 5800`):

| Rig firmware | What the receiver found |
|---|---|
| The first (312-line fields, not interlaced, picture down to sync level, late lines carried on, swing 6 MHz) | FAIL: lock lost 14 to 32 times a second, hundreds of vertical syncs passed over, the top of the swing folding over with the receiver on the rig's own number |
| 0.3.2 (interlaced 625 lines, picture scaled above blanking, fixed line grid, swing 4 MHz) with receiver `15dd885` | PASS: 100 s with no lock lost, 2889 fields taken and 1 passed over, black -4 IRE, white 100 IRE, the fetched picture at +0.95 against the one sent (`validation/txtest-2026-12-01/run11-rig032`). The rig's builder measured the same in three runs of 100 s |

What it took on this side:

- The receiver's own frequency on the rig's: the rig's swing is centred on its
  frequency. On those builds that meant `--freq` 2 MHz above the rig's number.
- The broad-pulse test now counts every reading (`15dd885`). The rig holds each
  transmitted sample for 125 ns, which puts a copy of its signal 8 MHz away;
  at a swing of 6 MHz the copy of the sync tip was 3.7 dB below the tip, and
  two of seven real broad pulses in one capture read as not broad.
- The tools no longer restart the board when they open the port: see
  [When the board does not start](#when-the-board-does-not-start).

Still open: on some runs line lock drops in spells with the rig counting no
late line, on 5800, 5840 and 5860 MHz alike. The level at the receiver moved
by more than 10 dB between runs with no setting changed.

## When it does not work

| What you see | Likely cause | Try |
|---|---|---|
| `present_pm=0`, `peak_db10` near the floor | Nothing on this frequency | `tools/fpv_scan.py PORT` to see where the level rises. Check the source's frequency |
| `bursts` counting, `RF_ON` and `RF_OFF` lines | The carrier comes and goes | Read `on_ms` and `off_ms`. `SCOPE 64 RF` to catch a burst |
| `clip_pm` above 0, `peak_db10` near 0 | Receiver overdriven | Lower `GAIN`, move apart, lower the source's power |
| Steady carrier, `hlock=0`, `locks=0` | The search finds no line sync: pulse width, line period, too little swing, or folding | `SCOPE`, then check widths and spacing in `scope-wave.svg` against the table above |
| `locks` and `losses` both counting, short `held_ms` | Sync edges leave the 0.6 us window, the carrier drops out, or the signal folds | `jitter_ns`, `odd`, and `scope-raster.png`: the sync should be one straight band down the left |
| `line_clamp=1` | Line period more than 0.5 % off | Fix the source's line clock |
| `hsync_ns` far from 4700 | The source's sync width | Set it to 4.7 us |
| `sync_pm` low while locked | Many lines without a measurable pulse | As for a flapping lock |
| `jitter_ns` in the hundreds | Line starts are uneven | Look for late lines in the raster |
| `edge_pm` above 0, `f_lo_khz` or `f_hi_khz` near +-5000 | The swing does not fit the window | Move `FREQ` to centre it, or reduce the source's swing |
| `under_pm` high, white comes out black | White folded over | The same |
| `hlock=1`, `vlock=0`, `broad=0` | No broad pulse seen | The source's vertical sync must stay low for most of 2 to 25 us after a line start or half-line |
| `vs_reject` counting | Fields are not 312.5 or 262.5 lines, and not equal fields the receiver follows | Check for `prog_lines` in the `SIG` line: without it the build is older than the change and needs flashing. With it, the field length changes from field to field, or lock is lost before the receiver has seen two fields |
| `white_ire` well above 100, `over_pm` above 0 | Picture too large against the sync | Reduce picture level at the source |
| `black_ire` well below 0 | Picture dips under blanking | Raise the source's black level |
| `GRAB` says `valid` 0 or many stale rows | No fresh locked picture | Get field lock first |
| `GRAB ERROR busy`, `SCOPE ERROR busy` | The last picture or capture is still leaving | Wait and ask again |
| `tx_drop` rising in `STATUS` | The computer is not reading fast enough | Read the port without pauses. Use a longer `MON` period |
| No reply at all | Another program holds the port, or the command went out while the board was starting | Close monitors. Wait for the `FPV prototype` line before sending |

## Not checked

- What the screen itself shows, on any of the boards. Everything here was read
  over USB.
- Touch presses. The touch chip answers, but no press has been seen.
- More than one picture to the SD card: one was saved and verified on the Touch-LCD-2.8 (below). `REC LIVE`, `REC LOG` and the BOOT button were not tried there.
- A build with the pinned SDK. Every board runs the ESP-IDF 5.5.1 test build.
- The LCD-2.73 build after these changes.
- The new measurements against a real, known-good camera transmitter. They
  were checked on synthetic PAL and NTSC in `tests/prototype/probe.c` (line
  63998 ns for 64000, sync 4693 ns for 4700, sync tip -18 kHz for 0, blanking
  1188 kHz for 1200, jitter floor about 26 ns) and run once on a live source
  that did not decode cleanly.
- What monitoring costs in capture time. Under 2 % is an estimate.
- The "good" values in the tables and the PASS, WARN and FAIL limits in
  `fpv_txtest.py`. They are engineering judgement, to be corrected as real
  sources are measured.
- The rig expectations above.
