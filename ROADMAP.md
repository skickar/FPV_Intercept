# FPV_Intercept engineering review

Reviewed 19 November 2026. This document proposes work; it does not claim that
the improvements below are implemented or measured. The prototype firmware on
the bench and the checked-in binaries remain the validated baseline.

## Completed in 0.2

Viewport-only double-buffered DMA, cached UI bands, fast grayscale expansion,
nonblocking telemetry that preserves sync, new timing/rate counters, and the
custom-frequency/gain fixes are implemented and bench-validated. Live NTSC
improved to approximately 15 Hz LCD refresh and 64% capture duty; see
[CONTINUITY-0.2.md](CONTINUITY-0.2.md). The original review below is retained as
a record; its descriptions of old behavior refer to 0.1. PAL, signal recovery,
latency, persistence and continuous-capture research remain future work.

## Original 0.1 baseline

Live NTSC at 5880 MHz is visually confirmed on the Waveshare C5 LCD. Measured
capture duty is approximately 40–42% while locked, and the display completes
about 5.5 refreshes/s. Grayscale resolution before scaling is 128 pixels/line.
See VALIDATION.md and validation/live-camera.txt.

## 1. Capture/display performance — first priority

- Instrument time spent waiting, copying dump RAM, discriminating FM, recovering
  sync, copying image rows, converting pixels, sending SPI, and yielding. Report
  deltas without resetting the decoder. Preserve explicit gap accounting.
- In main/fpv_lcd.c, update the 320 x 240 video viewport each refresh and redraw
  header/footer only when their contents change. That removes 25% of the current
  full-screen pixel traffic when the UI is unchanged.
- Replace repeated per-pixel divisions and text tests with precomputed x/y
  mappings, luma expansion tables and separately rendered UI strips.
- Evaluate larger strips and double-buffered SPI DMA. Currently each of 40
  strips waits for DMA and yields a tick, followed by another 20 ms frame delay.
  Balance the internal-RAM cost against capture continuity; faster LCD refresh
  alone is not a win if fewer video lines are received.
- Replace the unconditional main-task yield every 2 ms with measured scheduling
  that allows LCD/USB work without unnecessary capture delays.
- Avoid stopping cont_t, printing synchronous status, clearing H/V lock and
  restarting every two seconds in fpv_local.h. Snapshot counters into a bounded
  queue and preserve decoder timing while sending status asynchronously.

Acceptance: compare the same camera/channel, input conditions and firmware
configuration, measuring capture duty, image row coverage, completed refreshes,
lock recovery and latency. Do not call the LCD counter decoded-frame FPS.

## 2. Correctness and usability

- Separate a custom frequency from the channel-table index. Currently FREQ uses
  FPV_CHANNEL_COUNT as a sentinel, but entering TV again indexes the channel
  table at that value. Also normalize NEXT/PREV after a custom frequency.
- Preserve the requested gain in fpv_tune; it currently applies 50 first and the
  caller reapplies the requested value. Validate against gain_max(), not a
  separate hard-coded ceiling. Avoid duplicate OK messages.
- Give commands explicit acknowledgements and errors, and make USB detachment
  independent of reception. Add targeted tests for custom frequency -> console
  -> TV, scan transitions and command boundary handling.
- Save the last channel, gain and norm to NVS only when settings change. Make
  scan/resume behavior explicit at power-up.
- Add channel labels, lock-quality/row-coverage indicators and measured refresh
  rate to the UI. Frequency alone is insufficient to distinguish duplicate
  entries such as 5880 MHz in the supplied table.
- Exercise signal removal/reappearance, power cycles, PAL cameras, button bounce
  and long-duration reception. Consider frame/field ownership buffers if visible
  tearing remains after scheduling improvements.

## 3. Image quality and architecture

- Improve grayscale continuity before raising horizontal resolution or adding
  colour. Experiment with field reconstruction and missing-row replacement,
  while marking stale imagery and keeping latency measurable.
- Evaluate ESPsoup's coarse colour only after a compatible capture method and
  CPU headroom exist; it currently depends on PARLIO and is not available from
  our GPIO-free dump source.
- Revisit continuous capture as a separate hardware investigation. The standard
  eight-pad MODEM_DIAG loopback conflicts with this board's peripherals, and
  must not simply be enabled. Audit actual routing, pin ownership, DMA and
  SRAM limits before trying a board-specific alternative.
- If the single C5 cannot sustain sufficient acquisition and display work,
  compare an external display/decoder processor with a different board. Keep
  the existing single-board build as the reproducible baseline.

## Digital FPV feasibility

Receiving a digital signal's RF energy, recovering its transport bits and
displaying decoded video are different milestones. The C5's 5 GHz Wi-Fi radio
does not provide a universal digital FPV decoder.

| System | Required pipeline | Assessment for the present board |
|---|---|---|
| Analog FM FPV | FM discriminator, PAL/NTSC sync, luminance pixels | Working; optimize first |
| Walksnail Avatar | Its radio/link protocol, error correction and an H.265 video decoder | No realistic firmware-only path on this C5; use a compatible VRX and external processing for integration |
| HDZero | Its digital RF/baseband and uncompressed video transport | More attractive for dedicated SDR/FPGA research than a compressed system, but no demonstrated C5-only decoder; open goggle/VTX firmware is not a portable complete RF modem |
| Wi-Fi-based open FPV, e.g. wfb-ng/OpenIPC | Compatible packet capture, FEC/decryption as configured, video decoding | A more accessible software-receiver research direction, usually with a Linux host and suitable radio; not Walksnail/HDZero compatibility |

The practical digital extension is a compatible receiver -> HDMI capture ->
Linux/SBC processing and downscaling -> small preview frames to the C5 display.
That adds receiver/capture hardware and latency; the C5 acts as a UI/display.
The C5's fixed USB Serial/JTAG controller cannot host a UVC capture dongle.
Direct SDR decoding would be a separate FPGA/SoC project with continuous sample
transport, a documented/recovered PHY and appropriate video processing.

The constraints include radio transport and compute, not just codec choice:
40 MS/s at 4+4-bit I/Q is 40 MB/s, while the C5's native USB is full speed
(12 Mb/s bus rate; the existing receiver measures under 1 MB/s payload).
Streaming that raw signal to a PC over the existing USB port is not viable.

### Primary references

- [HDZero technology](https://www.hd-zero.com/technology): describes its
  uncompressed broadcast video transport.
- [HDZero VTX source](https://github.com/hd-zero/hdzero-vtx): its README says the
  firmware runs on the 8051 MCU built into the DM5680 baseband chip. This does
  not replace that chip with a software modem on the C5.
- [HDZero goggle source](https://github.com/hd-zero/hdzero-goggle).
- [Walksnail Avatar system guide](https://www.caddxfpv.com/blogs/news/walksnail-avatar-system-a-complete-guide):
  H.265 encoding/decoding and compatible receiver ecosystem.
- [Espressif C5 board specifications](https://docs.espressif.com/projects/esp-techpedia/en/latest/esp-friends/get-started/board-selection.html).
- [C5 USB Serial/JTAG limitations](https://docs.espressif.com/projects/esp-idf/en/latest/esp32c5/api-guides/usb-serial-jtag-console.html).
- [C5 full-speed USB](https://docs.espressif.com/projects/esp-dev-kits/en/latest/esp32c5/esp32-c5-devkitc-1/user_guide.html).
- [ESPsoup capture/DSP measurements](https://github.com/pit711/espsoup-firmware/blob/espsoup/docs/espsoup-c5.md).

The feasibility judgments are engineering assessments based on these sources
and this prototype's measured limits, not proofs that a future digital receiver
is impossible. No new digital decoder has been implemented or tested here.

## SD recording assessment

The onboard microSD socket shares SPI with the LCD, so recording competes for
bus time and CPU. Card write-latency spikes can create capture gaps unless
writes are isolated behind a bounded queue. The current driver configures SPI
MISO as unused; SD support also needs the board's GPIO5 MISO, SD SPI/FAT drivers,
new memory-budget checks and bus-arbitration validation. The initial assessment below is historical; recording is now implemented in
prototype 0.4.0-dev. See SD-LOGGING.md and SD-VALIDATION.md for actual rates and
remaining limits.

Start with timestamped source grayscale snapshots, not expanded RGB666:
128 x 240 x 15 = 460,800 bytes/s for NTSC (PAL 128 x 288 x 15 = 552,960 bytes/s).
The displayed 320 x 240 RGB666 image is 3,456,000 bytes/s at 15 Hz. These are
raw payload rates excluding filesystem and SPI overhead. Software JPEG or
video encoding would add CPU cost and needs separate profiling.

Use a fixed-size PSRAM queue, preallocated/chunked files and batched writes.
When the queue fills, drop recording frames and report the count rather than
stalling reception. Capture/display take precedence; measure their rates and
latency with recording off/on before choosing the supported record rate.
PSRAM buffering absorbs short stalls, not sustained bandwidth overload.
