# FPV_Intercept

An off-the-shelf video decoder for intercepting public analog streams: a
standalone receiver for analog 5.8 GHz FPV video on a **Waveshare
ESP32-C5-Touch-LCD-2.8** or **Waveshare ESP32-C5-LCD-2.73-EN**, using only the
board's own radio. It shows the picture in grey on the board's screen, saves
pictures to an SD card, and reports over USB what it receives.

This is a prototype derived from ESPsoup, not an official upstream release.

## What it can and cannot do

- **It only receives.** Neither ready-made image holds a command that switches
  the transmitter on, and no source file in this tree does. Checked on 5 Dec
  2026: the images hold none of the upstream test transmitter's commands, and
  the receiver's own code calls the radio library's transmit side only to stop
  a tone. It starts no Wi-Fi network, joins none and advertises nothing.
- **It decodes analog FM video that is sent in the clear**, the kind an analog
  FPV camera link sends on 5.8 GHz. Nothing is decrypted or broken into.
  Digital video links are not received.
- **What you may receive is a matter of your local law.** Receiving somebody
  else's transmission, recording it or passing it on is restricted in many
  places. Use it on your own transmitters or where you are allowed to.
- A grey picture of 128 samples a line, not gapless, not a flight receiver:
  [GUIDE.md](GUIDE.md) has the limits and what was and was not checked.

## Start here

1. Get a Waveshare ESP32-C5-Touch-LCD-2.8 and a USB-C cable.
2. Flash the ready-made image, with [esptool](https://github.com/espressif/esptool) 4.8 or newer:

   ```sh
   cd firmware/touch-lcd-2.8
   python -m esptool --chip esp32c5 -p PORT -b 460800 \
     --before default_reset --after watchdog_reset --no-stub write_flash "@flash_args"
   ```

   `manifest.json` beside it has the sizes and SHA-256 sums. It is a test
   build, made with ESP-IDF v5.5.1; see [Build](#build).
3. The board starts searching the channel list and stops on the first channel
   with a steady, unfolded picture. Tap the left or right third of the screen
   for the channel before or after; hold the left third to search again.
4. To save pictures, put a FAT-formatted card in before power-up: see
   [below](#saving-pictures-to-an-sd-card).

More:

- [GUIDE.md](GUIDE.md): flashing, the screen, every serial command, the
  computer tools, and how to use the receiver to test a video source.
- [`firmware/`](firmware/) holds the older prototype image for the LCD-2.73. It
  has none of the commands added since November (`GRAB`, `SIG`, `MON`,
  `SCOPE`); build that board from source for those.
- [SD-LOGGING.md](SD-LOGGING.md): the recorder in detail.

## Saving pictures to an SD card

1. Put a FAT-formatted card in the slot **before** the board is powered. The
   card is looked for once, at the start.
2. Tap BOOT for one picture. Hold BOOT for about 1.3 seconds for a picture
   every 10 seconds until you hold it again. Over USB: `SNAP`, `REC LIVE`,
   `REC EVERY 30` (10 to 3600 seconds), `REC LOG` (two a second), `REC OFF`.
3. Pictures go to `/FPVLOG/F0000001.PGM` and up: grey, 128 by 288 points for
   PAL or 128 by 240 for NTSC, with the frequency, the standard and a checksum
   in the file's comments. Nothing on the card is overwritten, formatted or
   deleted.
4. `SDSTATUS` says whether the card was found (`mounted=1 ready=1`) and how
   many pictures were saved. Wait for `queued=0 busy=0` before taking the card
   out or the power off.

A picture is saved only while the receiver holds a video lock. Recording is off
after every start; nothing about it is remembered.

Tried: on the LCD-2.73 in November 2026, where NTSC camera pictures were saved,
read back and their checksums verified ([SD-VALIDATION.md](SD-VALIDATION.md)).
On the Touch-LCD-2.8 on 1 Dec 2026, with a 32 GB card and a real PAL camera
transmitter on the air: the card mounted, `SNAP` saved
`/FPVLOG/F0000000.PGM` in just under a second, and `SDVERIFY` read it back with
the same checksum. `REC LIVE`, `REC LOG` and the BOOT button were not tried on
that board. Builds before that day's 15:20 did not start receiving at all with
a card in: the decoder could not get its memory (mended).

## Boards

Both boards carry the same ESP32-C5-WROOM-1-N32R8 module (32 MB flash, 8 MB
PSRAM) and run the same receiver and decoder. `main/fpv_board.h` holds the
differences; a build option selects the board.

| | ESP32-C5-LCD-2.73 | ESP32-C5-Touch-LCD-2.8 |
|---|---|---|
| Build defaults | `sdkconfig.defaults.waveshare` | add `sdkconfig.defaults.touch28` |
| Panel | 320 x 320 | ST7789, 240 x 320 glass used as 320 x 240 landscape |
| Picture | 320 x 240 between two text bands | 320 x 240 full screen, or 320 x 208 between two status bars |
| Controls | LEFT, RIGHT and BOOT buttons | touch (CST3530) and the BOOT button |
| I2C SDA / SCL | GPIO27 / GPIO26 | GPIO0 / GPIO1 |
| LCD DC / CS | GPIO4 / GPIO8 | GPIO9 / GPIO10 |
| SPI SCLK / MOSI / MISO | GPIO6 / GPIO7 / GPIO5 | GPIO6 / GPIO7 / GPIO8 |
| SD CS | GPIO9 | GPIO23 |
| LCD reset, backlight | CH32V003 EXIO0, PWM register | CH32V003 EXIO1, PWM register |
| Touch reset / interrupt | none | CH32V003 EXIO0 / GPIO5 |

On the Touch-LCD-2.8 the speaker amplifier (EXIO3) is held off. The audio
codec, IMU, RTC and humidity sensor are not used.

A dark-picture regression is under investigation. See
[REGRESSION-STUDY.md](REGRESSION-STUDY.md) for per-board firmware assignments,
matched test conditions and capture tools. The original board was restored to
0.2; the new study board runs 0.5. No causal fix is claimed yet.

Current development build **0.5.0-dev** adds button snapshot/auto controls, a
configurable interval and an RF baseband level display. See
[CONTROLS-0.5.md](CONTROLS-0.5.md). Version 0.4 introduced optional SD PGM snapshots, with
existing files preserved and recording **off by default**. A real NTSC camera
image was saved and read back with its CRC verified. `SNAP` saves one image;
`REC LIVE` targets one every 10 seconds, and `REC LOG` targets two per second
with a 5 Hz preview. Writes still cost capture time; see
[SD-LOGGING.md](SD-LOGGING.md) and [SD-VALIDATION.md](SD-VALIDATION.md).

Version 0.2 is bench-tested at 5880 MHz NTSC: approximately **15 Hz LCD refresh**
and **64% capture duty**, up from 5.5 Hz and 40–42% in version 0.1. The user
confirmed a correctly drawn, noticeably smoother live picture. See
[CONTINUITY-0.2.md](CONTINUITY-0.2.md) for measurements and limitations.

Version 0.3 added a selectable, bit-identical RAM discriminator and finer DSP
profiling. A short live A/B burst measured 63.7%
coverage with the flash control and 64.5% with the RAM candidate, both at
14.9 Hz LCD refresh with a correct picture. This small exploratory result needs
more repetitions; see [CAPTURE-0.3.md](CAPTURE-0.3.md). See
[CAPTURE-CHECKLIST.md](CAPTURE-CHECKLIST.md) and
[SD-RECORDING.md](SD-RECORDING.md) for the work checklist and proposed recording
modes. The initial SD proposal is superseded by SD-LOGGING.md.

## Upstream sources and credit

- Receiver, RF capture, PAL/NTSC timing recovery and integer video DSP:
  [ESPsoup firmware](https://github.com/pit711/espsoup-firmware) by Peter
  Holzhauser and contributors, commit `0a7a405b370b349c056184950aa54db4e6e92c04`.
  ESPsoup is based on [ESPARGOS ESP-SDR](https://github.com/ESPARGOS/esp-sdr).
  Original notices and GPL sources remain included; see `README-upstream.md`
  and `NOTICE`.
- Board connections and LCD initialization register values:
  [Waveshare ESP32-C5-LCD-2.73](https://github.com/waveshareteam/ESP32-C5-LCD-2.73),
  commit `418de818f4f40c5a04c4292dbe293bfaa1351068`. See
  `THIRD_PARTY-waveshare-LICENSE` (Apache-2.0). The bounded panel command loop,
  RGB666 renderer and standalone UI are new adaptations, not the vendor driver.
- Receiver architecture and robust ROM-loader cleanup were studied from
  [C5VRX](https://github.com/Twotoz/C5VRX) by **Twotoz and the C5VRX contributors**,
  commit `8b60fef0f43f43a5305d941568c5975386867fc0`, `main/rf.c`.
  Its loader cleanup is adapted in `fpv_local.h`; its BitScrambler demodulator
  and resistor DAC are not part of this prototype. Visit the
  [official C5VRX website](https://twotoz.github.io/C5VRX/) for the original
  project and its Discord invite. This is not an official C5VRX release.
  See `THIRD_PARTY-C5VRX-LICENSE` (GPL-3.0-only).
- ESP32-C5-Touch-LCD-2.8 connections, CH32V003 pin purposes and the CST3530
  touch report layout:
  [Waveshare ESP32-C5-Touch-LCD-2.8](https://github.com/waveshareteam/ESP32-C5-Touch-LCD-2.8),
  commit `0196dcb7e601d6faa1c33785a71f6b0c35b532e6` (Apache-2.0). The ST7789
  start-up, landscape layout, touch task and zone gestures are new code, not
  the vendor BSP or its LVGL adapter.
- `babyape-vtx.json` is the user-supplied Betaflight channel table from
  [DarwinFPV's hosted file](https://cdn.shopify.com/s/files/1/0585/5841/5023/files/200mW.json?v=1692603923).
  It contains 43 nonzero entries / 36 distinct frequencies. Zero entries are
  omitted. The power table is informational; this firmware never controls TX.
- ESP-DSP is vendored at `a53a0756833c045311ea1d79a2badf495cdfde4c` with its license.

The combined firmware is distributed under GPL version 3, preserving upstream
component licenses and notices. All corresponding application source is included.

See [ROADMAP.md](ROADMAP.md) for the prioritized performance review and digital
FPV feasibility assessment.

## Prototype behavior

- C5 radio receives analog 5.8 GHz FM video; no RX5808 or external video decoder.
- ESPsoup finite-dump engine at 20 MS/s, integer FM discriminator and sync recovery.
- Grayscale image: 128 samples per line, scaled to a 320 x 240 picture inside
  the square 320 x 320 LCD; PAL fields map 288 rows, NTSC fields 240.
- PSRAM holds the latest image rows. Two independent eight-row DMA buffers
  stream RGB666; the 320 x 240 viewport refreshes at a configurable 1–20 Hz
  (15 Hz default), and static UI bands update only when changed.
- Telemetry uses a bounded nonblocking USB queue and does not reset capture or
  PAL/NTSC sync. Disconnecting the host drops new messages when the queue is full.
- Capture gaps are measured. This build does **not** promise gapless reception,
  full analog resolution, flight-grade latency, audio, or colour.
- Starts scanning the Baby Ape channel list; a sustained H/V sync lock stops it.
  The scan does not establish which channel is configured in Betaflight.
- No Wi-Fi association, AP, BLE advertising or transmit commands are used.

The normal PARLIO capture outputs are **disabled**: the upstream pin map
conflicts with this board's LCD and buttons. No free-pad mapping is assumed.
The SD card is mounted before LCD traffic, with formatting disabled and new
files created exclusively. Recording stays off until requested; UART0 is disabled.

## Controls

Tap LEFT/RIGHT: previous/next channel. Tap BOOT: save one snapshot. Hold BOOT
for about 1.3 seconds: toggle periodic snapshots. Hold LEFT for about 1.3 seconds:
toggle scanning. Long presses never also trigger the short action. Recording
starts off at boot; the periodic interval defaults to 10 seconds. Button presses
are debounced; simultaneous-button chords are ignored.

On the **Touch-LCD-2.8** the screen's left and right thirds stand in for the
LEFT and RIGHT buttons, with the same tap and hold meanings; BOOT is unchanged.
The middle third is new: tap it to hide or show the two status bars (a live
picture then uses all 240 rows), hold it for about 1.3 seconds to turn the
picture half a turn. The turn is stored and survives a restart. Without a
picture the bars always show and the empty picture area lists these gestures.
The top bar reads frequency and RF level; the bottom bar reads the video state
and the card state, or the latest notice for three seconds.

USB serial commands, newline terminated:

| Command | Action |
|---|---|
| `STATUS` | Frequency, detected norm, H/V lock, capture duty, processed/display counters and memory |
| `FREQ 5805` | Tune to a transmitter on that channel frequency; the receiver itself listens 1 MHz above it (`OFFSET -5..5` changes that; ESPsoup's own rule is `OFFSET -2`) |
| `SCAN` / `STOP` | Start / stop channel search; STOP keeps receiving on the current frequency |
| `NEXT` / `PREV` | Step through the supplied VTX table |
| `NORM 0` / `1` / `2` | Automatic / PAL / NTSC |
| `GAIN 50` | Fixed receiver gain code, not calibrated dB |
| `HOT 0` / `HOT 1` | Original flash / candidate internal-RAM FM discriminator; switches without clearing sync |
| `LCDHZ 15` | Set target video refresh rate, 1–20 Hz; achieved rate appears as `hz10` |
| `TEST ON` / `TEST OFF` | Clearly labelled synthetic grayscale bars / received picture |
| `SNAP` | Request one SD image from valid video or the labelled test pattern |
| `REC LIVE` / `REC LOG` | Start sparse / dedicated snapshot recording |
| `REC EVERY 30` | Start periodic snapshots every 30 seconds; accepts 10–3600 seconds |
| `REC OFF` | Stop new recording and drain queued images; restore 15 Hz preview |
| `SDSTATUS` | Recorder state, counts, errors, I/O timings, free space and last file |
| `SDVERIFY` | Read back and CRC-check the last completed snapshot while recording is idle |
| `SDGET` | Export that file from the diagnostic console only |
| `CONSOLE` | Stop standalone reception and enter the upstream diagnostic console; recorder must be idle |
| `TV` | Restart standalone reception from the diagnostic console |
| `DFU` | Stop capture and reboot into the ROM downloader |
| `BOARD` | Board name and whether the IO expander answered; on the Touch-LCD-2.8 also touch state, last contact and interrupt counts |
| `FLIP` / `BARS` | Touch-LCD-2.8 only: turn the picture half a turn (stored) / hide or show the status bars |
| `GRAB` | Send the picture store over USB: a line `GRAB width height MHz norm valid synthetic stale_rows bytes crc32`, then that many raw 8-bit pixels. `valid` is 0 when the rows are not a locked, fresh picture. `tools/fpv_scan.py` reads it |
| `SIG` | One signal report line: carrier presence and bursts, level and clipping, lock, line period, sync width and jitter, sync-tip and blanking frequency, frequency range, vertical sync counts, picture levels. With `MON` off it gathers for half a second first. Fields are listed in [GUIDE.md](GUIDE.md#the-sig-line) |
| `MON ON` / `MON 500` / `MON OFF` | A `SIG` line every period (100 to 10000 ms, 1000 at power-up) and an `EVT` line at each change of carrier or lock: `RF_ON`, `RF_OFF`, `HLOCK`, `VLOCK`, `UNLOCK` |
| `SCOPE [n] [NOW\|RF\|LOCK]` / `SCOPE OFF` | Send what the decoder was given: a header line, then for one block its 8192 raw samples and 2048 frequency bins, or for 2 to 64 blocks the bins of each led by the count of samples lost before it. `RF` waits for a carrier, `LOCK` for line lock, `SCOPE OFF` stops waiting. Layout in [GUIDE.md](GUIDE.md#scope-the-raw-signal) |

`lcd` counts completed video-viewport transfers, including the synthetic test.
It is not decoded video-frame FPS or glass-to-glass FPS. `hz10` is achieved
viewport transfers/s multiplied by 10; static no-signal video is not resent.
`lines` counts accepted active VLOCK line records; `lps` is its interval rate.
`duty_permille`, `lost`, `sync`, `relocks` and timing fields describe the latest
reporting interval (`dt_us`); counters remain intact across status reports.
`tx_drop` counts messages dropped because the bounded USB queue was full.
Phase timings are wall-time measurements that can include preemption; do not
sum them as independent CPU utilization.
The decoder profiling fields are `hot`, `disc_us`, `sync_us` and `slice_us`. The three DSP
phase timings subdivide decoder work, including preemption; `hot` is the path
selected at report time. Discard an interval spanning a HOT transition when
comparing paths. The new status fields do not represent extra processing stages.
`rf_db10` is a smoothed, DC-rejected baseband level in tenths of dBFS, with
manual `gain` reported alongside it. It includes noise/interference and is not
calibrated antenna RSSI in dBm. RF text redraws at most once per second.
Without a recent valid line the display says NO VIDEO LOCK, hiding stale imagery.

## Build

ESP-IDF must be at `25fe69f946311abdaf9ad56591f25fedbc20ac98` (reports 6.2).
After installing its C5 tools and exporting that SDK, run from this directory:

```sh
idf.py -B build -DIDF_TARGET=esp32c5 \
  '-DSDKCONFIG_DEFAULTS=sdkconfig.defaults.esp32c5;sdkconfig.defaults.waveshare' build
```

For the Touch-LCD-2.8 add its defaults and keep a separate build directory:

```sh
idf.py -B build-touch28 -DIDF_TARGET=esp32c5 -DSDKCONFIG=build-touch28/sdkconfig \
  '-DSDKCONFIG_DEFAULTS=sdkconfig.defaults.esp32c5;sdkconfig.defaults.waveshare;sdkconfig.defaults.touch28' build
```

The receiver also compiles with ESP-IDF v5.5.1 (same command, build directory
`build-touch28-idf551`). That is a test build only: the radio code is validated
on the pinned commit. Every Touch-LCD-2.8 image so far, the ready-made one
included, is such a test build. `.github/workflows/build-boards.yml` builds
both boards with the pinned commit when it is started by hand. Its first run,
on 5 Dec 2026, built both boards from that day's sources. The images it made
are kept with that run on GitHub for 30 days; none of them has been on a
board.

What v5.5.1 builds did on Touch-LCD-2.8 boards:

- 29 November 2026, no video transmitter on the air: capture ran, the level
  rose from the -57 dBFS floor to -29 dBFS on an occupied Wi-Fi channel
  (5745 MHz) and stayed at the floor on empty frequencies.
- 30 November 2026, one PAL camera transmitter nearby: horizontal and vertical
  lock on every table channel from 5760 to 5790 MHz at -1 to -16 dBFS, none
  elsewhere. Pictures fetched with `GRAB` showed the camera scene and its text
  overlay. On 5780 MHz the white text came out black; on 5785 MHz it was white
  and more lines tore.
- 1 December 2026, the same transmitter, on channel F3 (5780 MHz): PAL,
  interlaced, sync tip at the lowest frequency, 64.000 us lines, blanking
  within 0.1 MHz of the channel's number and white about 2.4 MHz above it.
  That explained the day before: the receiver listened 2 MHz below the number
  given, which put white at the edge of what the decoder can follow. With the
  receiver at 5781 MHz the test passed and the text was white
  (`validation/txtest-2026-12-01/`). The receiver now listens 1 MHz above the
  number given. One picture was saved to an SD card and read back.

Not checked on these boards: the picture on the screen itself, touch presses,
`REC LIVE`, `REC LOG` and the BOOT button, the new tuning rule on the air, and
an image built with the pinned SDK running on a board.

`tools/fpv_scan.py PORT` steps the receiver through the channel table over USB
and prints level and lock for each channel; `--watch 600` lets the board scan
and fetches pictures at the first video lock; `--test` fetches the test bars.

`tools/fpv_txtest.py PORT --freq 5800` tests a video source against the
receiver. It tunes, turns `MON` on, prints each `SIG` and `EVT` line for
`--seconds`, fetches `SCOPE` captures and the picture, and writes a report
with a PASS, WARN or FAIL line for carrier, level, line lock, line period,
sync width, frequency range, vertical sync, picture levels and picture.
`SIG`, `MON` and `SCOPE` were added on 1 December 2026, built with ESP-IDF
v5.5.1 and run on one Touch-LCD-2.8. They take capture time only while in
use. `tests/prototype/probe.c` checks the measurements on synthetic PAL and
NTSC. See [GUIDE.md](GUIDE.md).

Flashing is in [GUIDE.md](GUIDE.md), "Flash". End with
`--after watchdog_reset`: a restart through the USB unit alone does not reset
the radio and can leave the board hanging in its boot ROM. On a board that
already runs the receiver, send `DFU` first and flash with
`--before no_reset --after watchdog_reset`. The boards have 32 MB flash, 8 MB
PSRAM and a 48 MHz crystal.

## Validation

Live reception was first confirmed on the LCD-2.73: **5880 MHz, NTSC**, H/V sync locked,
automatic scan stopped, and the user reports a visible live camera picture.
Version 0.2 refreshes the LCD at approximately 15 Hz and captures about 64% of
samples while locked in the short NTSC bench test. The remaining sample gaps
are measured; reception is not gapless.


See `VALIDATION.md` for actual build and bench results. The tested build configuration is saved in `sdkconfig.prototype`. A successful DMA transfer
does not prove physical LCD orientation or a live camera image; those need a
panel observation and a powered analog VTX.
