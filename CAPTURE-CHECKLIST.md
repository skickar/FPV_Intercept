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
- [ ] Inspect its filesystem and available space without formatting or changing existing files.
- [ ] Add optional SD initialization with GPIO5 MISO and GPIO9 CS; never format automatically.
- [ ] Initialize the card before LCD traffic, as required by the shared SPI startup sequence.
- [ ] Verify no-card, failed mount and read/write error cases leave reception usable.
- [ ] Implement timestamped native grayscale records and per-row validity/age metadata.
- [ ] Implement a fixed PSRAM queue, exclusive buffer ownership and drop counters.
- [ ] Add one low-priority writer and explicit shared-SPI scheduling between LCD updates.
- [ ] Add explicit start/stop, free-space limit and file recovery after interrupted writes.
- [ ] Measure card write tail latency with synthetic data and the transmitter off.
- [ ] Validate snapshot-first recording and replay with synthetic patterns.
- [ ] Measure live-only vs sparse snapshots vs log mode with the same live input.
- [ ] Select supported rates from measurements; document capture/refresh impact and dropped records.

Do not enable SD writes by default before card and contention tests pass. SD
recording is a planned follow-up, not part of the decoder A/B firmware.
