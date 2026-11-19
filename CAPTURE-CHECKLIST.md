# Capture improvements and SD recording checklist

This is the next iteration after prototype 0.2. A checked implementation item
does not imply a live RF or SD-card test. Keep the Baby Ape off except for
explicitly requested, bounded video bursts.

## Capture work, in order

- [x] Preserve the 0.2 baseline and its live measurements (64.2% duty, 14.9 Hz).
- [x] Record the baseline on-device decoder benchmark with the transmitter off.
- [x] Add a selectable internal-RAM FM discriminator with the original as control.
- [x] Add separate discriminator, sync and pixel-slicing interval timings.
- [x] Verify bit-exact discriminator output, existing DSP vectors, build and SRAM guard.
- [x] Run the RAM/control benchmark on the physical board without a transmitter.
- [x] Compare capture duty, accepted lines, lock/relocks, refresh and memory in a short live A/B burst.
- [x] Retain the RAM path after a modest positive short-burst result; keep the control for diagnosis.
- [ ] Evaluate selective optimization of the next measured bottleneck.
- [ ] Evaluate DC calibration and controlled gain sweeps separately, including retune recovery.
- [ ] Test weak-signal recovery and stale-line handling with repeatable RF conditions.

## SD introduction, in order

- [x] Define live/snapshot/log modes and shared-bus limits in SD-RECORDING.md.
- [x] Confirm a microSD card is installed; the user requires existing files be preserved.
- [x] Mount the existing filesystem and inspect free space without formatting or changing existing files.
- [x] Add optional SD initialization with GPIO5 MISO and GPIO9 CS; never format automatically.
- [x] Initialize the card before LCD traffic, as required by the shared SPI startup sequence.
- [ ] Verify no-card, failed mount and read/write error cases leave reception usable.
- [x] Implement timestamped native grayscale PGM records and per-row validity/age metadata.
- [x] Implement a fixed PSRAM queue, exclusive buffer ownership and drop counters.
- [x] Add one writer at priority 1 and explicit shared-SPI scheduling between LCD updates.
- [x] Add explicit start/stop and free-space limit; completed files have size/CRC checks.
- [ ] Qualify interrupted-write/FAT recovery without risking the user's existing data.
- [x] Measure card write tail latency with synthetic data and the transmitter off.
- [x] Validate snapshot-first recording and replay with synthetic patterns.
- [ ] Measure live-only vs sparse snapshots vs log mode with the same live input.
- [x] Select conservative starting rates from synthetic measurements; document capture/refresh impact and dropped records.

SD recording is implemented in 0.4.0-dev and remains off by default. Synthetic
mode tests and one real snapshot passed; see SD-VALIDATION.md. A matched live
comparison across all modes and visual quality regression tests remain pending.


## Standalone controls and level display (0.5)

- [x] BOOT short snapshot / long periodic-record toggle without a short action on long release.
- [x] LEFT/RIGHT channel steps and LEFT hold scan toggle, debounce and chord suppression.
- [x] Configurable sparse interval (10–3600 s); invalid values preserve the current setting.
- [x] Manual snapshots preserve the next periodic deadline; no-video opportunities skip empty writes.
- [x] Relative RF baseband dBFS with gain shown, DC rejection and bounded update/redraw rates.
- [x] Host gesture/power reference tests, cross-build/SRAM guards and on-board periodic recording/read-back.
- [x] User button feedback check and cached command-history correlation.
- [ ] Calibrated antenna strength/RSSI or SNR measurement; current meter is uncalibrated baseband power.


## Dark-picture regression study preparation

- [x] Restore original 8F:64 board to the verified 0.2 artifact; preserve development source.
- [x] Identify/probe and flash only the new 8F:B0 board with 0.5; verify firmware/version and fixed settings.
- [x] Audit unchanged luminance/gain helpers and record frequency/ADC-level confounders.
- [x] Stage verified 0.2/0.3/0.4/0.5 app images for same-board crossover/bisection.
- [x] Prepare identity-checked simultaneous telemetry and offline native-PGM statistics; test guards/CRC handling.
- [ ] Reconnect original control, verify its boot and apply identical settings to both boards.
- [ ] Run matched eight-second video comparison and record visual evidence with fixed scene/lighting.
- [ ] Isolate firmware, gain, card state and recording work in separate tests; confirm a reproducible fix.
