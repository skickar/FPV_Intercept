# FPV_Intercept

Standalone grayscale analog FPV receiver for **Waveshare ESP32-C5-LCD-2.73-EN**.
This is a prototype derived from ESPsoup, not an official upstream release.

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

USB serial commands, newline terminated:

| Command | Action |
|---|---|
| `STATUS` | Frequency, detected norm, H/V lock, capture duty, processed/display counters and memory |
| `FREQ 5805` | Tune that **video carrier**, with the receiver LO 2 MHz below it |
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

Use the generated `flash_args.json` for exact offsets. Initial flashing uses
the bench's server-side esptool and native `usb-reset`, verified for this
board's C5HR8 revision 1.2. Once the prototype runs, issue `DFU`, wait for the
loader, then flash with `before=no-reset`, `after=watchdog-reset`.
The board has 32 MB flash / 8 MB PSRAM / 48 MHz crystal, physically verified.

## Validation

Live reception is confirmed on this board: **5880 MHz, NTSC**, H/V sync locked,
automatic scan stopped, and the user reports a visible live camera picture.
Version 0.2 refreshes the LCD at approximately 15 Hz and captures about 64% of
samples while locked in the short NTSC bench test. The remaining sample gaps
are measured; reception is not gapless.


See `VALIDATION.md` for actual build and bench results. The tested build configuration is saved in `sdkconfig.prototype`. A successful DMA transfer
does not prove physical LCD orientation or a live camera image; those need a
panel observation and a powered analog VTX.
