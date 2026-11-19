# FPV_Intercept

Standalone grayscale analog FPV receiver for **Waveshare ESP32-C5-LCD-2.73-EN**.
This is a prototype derived from ESPsoup, not an official upstream release.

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
- PSRAM holds the latest image rows; SPI DMA sends RGB666 in eight-row strips.
- Capture gaps are measured. This build does **not** promise gapless reception,
  full analog resolution, flight-grade latency, audio, or colour.
- Starts scanning the Baby Ape channel list; a sustained H/V sync lock stops it.
  The scan does not establish which channel is configured in Betaflight.
- No Wi-Fi association, AP, BLE advertising or transmit commands are used.

The normal PARLIO capture outputs are **disabled**: the upstream pin map
conflicts with this board's LCD and buttons. No free-pad mapping is assumed.
The SD socket stays deselected and is not mounted; UART0 is disabled.

## Controls

Left button: previous table entry. Right: next entry. BOOT: toggle scanning.

USB serial commands, newline terminated:

| Command | Action |
|---|---|
| `STATUS` | Frequency, detected norm, H/V lock, capture duty, processed/display counters and memory |
| `FREQ 5805` | Tune that **video carrier**, with the receiver LO 2 MHz below it |
| `SCAN` / `STOP` | Start / stop channel search; STOP keeps receiving on the current frequency |
| `NEXT` / `PREV` | Step through the supplied VTX table |
| `NORM 0` / `1` / `2` | Automatic / PAL / NTSC |
| `GAIN 50` | Fixed receiver gain code, not calibrated dB |
| `TEST ON` / `TEST OFF` | Clearly labelled synthetic grayscale bars / received picture |
| `CONSOLE` | Stop standalone reception and enter the upstream diagnostic console |
| `TV` | Restart standalone reception from the diagnostic console |
| `DFU` | Stop capture and reboot into the ROM downloader |

`lcd` is completed LCD refresh count, not decoded video frames or measured
glass-to-glass FPS. `lines` is the count of active VLOCK line records accepted.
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
The initial implementation refreshes the LCD at about 5.5 Hz and captures
about 40–42% of samples while locked; reducing these gaps is the next priority.


See `VALIDATION.md` for actual build and bench results. The tested build configuration is saved in `sdkconfig.prototype`. A successful DMA transfer
does not prove physical LCD orientation or a live camera image; those need a
panel observation and a powered analog VTX.
