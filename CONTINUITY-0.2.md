# Analog continuity and display improvements — prototype 0.2

## Measured result

On the same Waveshare ESP32-C5-LCD-2.73-EN and Baby Ape NTSC source at
5880 MHz, the user confirmed **“Correct picture and smoother.”** One 10-second
telemetry recording contains five locked status intervals:

| Metric | Prototype 0.1 baseline | Prototype 0.2 |
|---|---:|---:|
| LCD refresh | approximately 5.5 Hz | 14.4–14.9 Hz, median 14.9 |
| RF capture duty while locked | 40.4–41.9% | 64.1–64.2% |
| Accepted active picture lines/s | approximately 5,100 | 8,000–8,043 |
| Decoder relocks during recorded burst | not instrumented as intervals | 0 |
| Dropped telemetry messages | not instrumented | 0 |
| Free internal heap | 49,087 bytes | 40,351 bytes, unchanged across the burst |
| Free PSRAM | 8,322,312 bytes | 8,322,312 bytes, unchanged across the burst |

This is approximately 2.7 times the display refresh rate and about 23 percentage
points more RF coverage. RF input power and propagation were not calibrated
between runs. These are short bench measurements, not range/latency or long-run
qualification. A screen refresh is not necessarily a complete newly decoded
camera frame, since missing source lines are retained from earlier reception.

## Changes

- Keep the finite-dump capture engine and PAL/NTSC timing state running during
  status reporting. A bounded 1 KB queue sends USB output incrementally;
  backpressure drops whole new messages instead of blocking capture.
- Stream only the 320 x 240 picture viewport each refresh. Header and footer
  are redrawn only when their text changes. A static no-signal viewport is not
  continuously resent.
- Set the LCD address window once per rectangle and send subsequent DMA chunks
  as data-only transfers. Double buffering allows one eight-row buffer to be
  prepared while another transfers. Buffers are recycled only after ordered
  completion callbacks.
- Replace per-pixel division/text checks with exact 128 -> 320 nearest-neighbour
  expansion (3+2 repetitions per source pair). RGB666 and panel SPI frequency
  remain unchanged.
- Run the display task at priority 2, blocking on DMA; the priority-1 receiver
  no longer sleeps every 2 ms to give the display time. An occasional 1 ms yield
  lets idle work run. The renderer uses a configurable frame deadline rather
  than a sleep after every stripe. Default target is 15 Hz.
- Add interval capture/refresh/line-rate, phase-timing, memory and telemetry-drop
  measurements. Reading status no longer clears sync or counters.
- Separate a custom frequency from the channel index, preventing the prior
  out-of-range access when returning from the diagnostic console. Retuning
  preserves the requested gain rather than briefly forcing code 50.

## Validation

- Pinned ESP-IDF cross-build and the existing SRAM linker guards passed.
  Static BSS ends at 0x4081a8c8, below the protected 0x40820000 bank boundary.
- Original integer DSP/vector tests passed.
- AddressSanitizer/UndefinedBehaviorSanitizer pixel tests passed, including a
  comparison of the fast expansion against the original mathematical mapping
  for all 256 source-pattern offsets and every RGB output byte.
- Candidate flashed through software DFU; written-data hash verified.
- Synthetic test bars achieved 15 Hz without the drone. This test was labelled
  synthetic and was disabled before live reception.
- The live burst retained NTSC H/V lock, zero relocks and stable memory; the user
  confirmed the picture was correct and visibly smoother.
- Following power-off of the video source, a fresh eight-second recording shows
  H/V lock cleared, accepted-line count stopped, no synthetic pattern enabled,
  and zero SPI bytes for the cached static no-signal screen. Memory stayed stable.
- With a custom 5880 MHz frequency selected, CONSOLE -> FWOPT? -> TV returned
  to standalone reception without a crash or memory loss. The capability reply
  confirmed waveshare-proto0.2.
- The final metadata-only rebuild identifies the firmware as 0.2.0 and the
  ESPsoup capability string as waveshare-proto0.2; application behavior is the
  same code used in the live burst.

Raw recordings are in validation/continuity-*.jsonl; numeric live summaries are
in validation/continuity-live-summary.json. Timings measure wall time and can
include higher-priority work; they are not independent CPU usage percentages.

## Remaining constraints

- Capture is still gapped: approximately 36% of sample time is missing in this
  locked test. The memory copy and scalar video DSP remain substantial costs.
- The 128-pixel source resolution and grayscale video are unchanged.
- No PAL hardware test, calibrated end-to-end latency, weak-signal/range test,
  physical USB-disconnect test or long-duration locked soak was performed.
- The stock PARLIO GPIO loopback remains disabled; this update does not change
  pin ownership or bypass the modem-owned SRAM protection.

The drone can remain off. Another video burst is needed only for a subsequent
change that requires real camera input, not for documentation or packaging.
