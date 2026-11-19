# Dark-picture regression study

## Board and firmware assignment

| Role | USB/base MAC | Image | State at preparation |
|---|---|---|---|
| Original control | 10:BD:A3:DD:8F:64 | Prototype 0.2, commit 6548544 | Original image flashed and hash verified; then disconnected/replaced before fresh boot verification |
| New candidate | 10:BD:A3:DD:8F:B0 | Prototype 0.5, commit e19031e | C5HR8 rev 1.2, 48 MHz crystal, 32 MB flash, 8 MB PSRAM; all images flashed/hash verified and FWOPT 0.5 confirmed |

The new board occupied AUTO-5 during preparation. Slot names identify USB
ports, not boards: the old and new devices used the same slot at different
times. A separate connected device is outside this task and is not a control.
Identify by USB identity before every configuration/flash operation. Preserve
the original control at 0.2; use the new board for later firmware crossovers.
Do not substitute another connected board for a missing control.

The candidate is set to carrier 5880 MHz, manual gain code 50, forced NTSC
(`NORM 2`), 15 Hz LCD target, scanning off, TEST OFF and REC OFF. Its detected
norm can remain 0 before signal acquisition even when NTSC was requested.
SD mount timed out on this new board (`mounted=0`, error 263); presence and
condition of its card are not confirmed. RF reception is running without
recording. Do not format a card to make this study work.

## Evidence and competing explanations

The user reports recognizable video that became unusually dark, and earlier
reported improvement after recording and test output were disabled. This is
treated as a real quality report, not dismissed as test bars. No matched
brightness comparison has yet established its cause.

1. **Frequency/scan state.** Immediately before rollback the receiver reported
   5865 MHz, while the known working camera carrier was 5880 MHz. Another
   earlier state was 5885 MHz. These are actual receiver settings, not proof
   of the transmitter's current channel. Wrong/adjacent tuning and aliases
   must be excluded before attributing the image change to firmware.
2. **Gain/overload.** At code 50, 0.5 telemetry rose from roughly -52.4 dBFS
   without video to about -0.3 dBFS with video. That is near the defined ADC
   full-scale reference. It motivates checking clipping/gain, but is not a
   calibrated antenna measurement or proof of the dark-picture cause.
3. **Capture gaps and memory placement.** SD startup/allocation, write work,
   shared-SPI scheduling, new text strips and instruction placement can affect
   timing and line/sync reconstruction. Recording-off, card-absent and
   card-present/idle are distinct conditions and must be recorded.
4. **Hardware/source differences.** Two receivers have different antennas,
   orientation, calibration and placement. Camera exposure, lighting, VTX
   power/channel, thermal state and supply voltage can also change. A two-board
   difference alone is not a firmware verdict.

Static comparison between 6548544 and e19031e found the complete
`main/fpv_pixels.h` luminance/expansion helpers and `main/common/burst_gain.h`
gain-setting code byte-identical. The video DSP header adds the optional
bit-identical RAM discriminator wrapper/dispatch and a config field; it does
not deliberately change the FM or grayscale formulas. This narrows the search
but does not rule out timing, memory, RF initialization or display interactions.

## First controlled comparison

- Reconnect and identify the original control. Confirm FWOPT 0.2 and candidate
  FWOPT 0.5; do not infer firmware from slot labels or the ZIP filename.
- Reconfirm the transmitter's actual channel/standard and power. Start from
  the last confirmed 5880 MHz NTSC settings. Leave the drone off during setup.
- Set **both** to `FREQ 5880`, `GAIN 50`, `NORM 2`, `LCDHZ 15`, `TEST OFF`.
  FREQ stops scanning. On the candidate issue `REC OFF` and wait for zero
  outstanding writes. Record actual card/mount state and manual gain.
- Use one static, evenly lit scene containing black, mid-gray and white.
  Keep camera, lighting, transmitter and receivers stationary. Observe both
  displays under the same viewing/brightness conditions. Keep the LCD backlight
  setting the same; record panel appearance separately from decoded pixels.
- Request one **8-second maximum capture window** with the user powering video
  only for that burst. Tell the user to switch it off immediately at window
  end, then analyze while it cools. Do not leave it on during setup or flashing.
- Capture simultaneous telemetry. Exclude first/transition intervals and those
  lacking sustained H/V lock. Record frequency, gain availability, norm, duty,
  accepted lines/s, relocks, display rate, free memory, candidate RF level and
  SD state. Missing old-firmware fields are missing, not zero measurements.
- Record whether each picture has black crush, reduced midtones, blown whites,
  rolling/tearing or simply stale/missing rows. Throughput figures alone cannot
  establish image brightness or glass-to-glass latency.

## Isolate one variable at a time

| Test | Hold fixed | Change / interpretation |
|---|---|---|
| Same-board firmware crossover | New receiver, source, placement, gain/frequency, bootloader/partitions/NVS | 0.5 -> 0.2 -> 0.5 app-only images. If the defect follows firmware on the same hardware, narrow software changes; if not, inspect hardware/source conditions. Leave the original control alone. |
| Version bisection | Same new board and setup | Archived 0.2 -> 0.3 -> 0.4 -> 0.5. The first reproducibly bad version localizes the change set. |
| Discriminator placement | 0.5, REC OFF, fixed settings | HOT 0 vs HOT 1. No math difference is intended; investigate any reproducible image difference. |
| Gain | Both fixed on the actual carrier; same scene/source power | Separate cool bursts at matching gain codes, starting 50 then lower codes such as 40/30. Codes are not calibrated dB. Look for reduced overload without losing sync. |
| Card allocation | Same 0.5 image, no recording | Card absent vs installed/mounted at boot. Do not hot-mount behind active LCD traffic. Preserve existing files. |
| Recording load | Stable 0.5 baseline first | REC OFF -> one SNAP -> sparse REC LIVE. Test REC LOG only after baseline quality is acceptable. |

Do not combine a gain change, retune, new firmware and recording toggle in one
claim of a fix. Each setting/burst needs its own run metadata. Firmware swaps
on the new board use app-only offset 0x10000 after verified loader entry; do not
erase NVS or the SD card between crossover runs.

## Capture tools

Run on workbench6. `regression_capture.py identify` lists USB identities without
changing devices. A normal capture requires both exact IDs, and refuses a
missing/duplicate role before creating logs:

```sh
python3 /home/pi/fpv-c5-prototype/regression_capture.py identify
python3 /home/pi/fpv-c5-prototype/regression_capture.py capture \
  --seconds 8 --output /home/pi/fpv-c5-prototype/study/run-001
```

The tool reads the existing serial fan-outs simultaneously, never opens USB
directly and never sends configuration or transmitter commands. It prints a
window-finished/power-off prompt before post-capture checks. USB event-sequence
and identity checks invalidate results after a reconnect/swap. Logs and
metadata are written exclusively to a new directory. `--candidate-only` is
for preflight and is explicitly labelled **not an A/B comparison**.

`regression_frame_stats.py file.pgm [...]` reports mean, median, percentiles
and black/white endpoint fractions from native FPV PGM files and verifies an
embedded pixel CRC. Compare only the same static scene and native export path.
Rendered endpoint fractions are not ADC clipping. LCD photographs require
fixed exposure and viewing conditions; they are not interchangeable with
native pixels. Original 0.2 has no SD snapshot/export feature, so native-image
comparison needs a separately identified, minimal diagnostic build on the new
board; it must not silently replace the exact stable control.

## Completion criteria

- Reproduce the quality difference under matched settings and identify the
  first bad condition/version, with repeated short bursts if needed.
- Distinguish decoded-luminance change from panel/backlight appearance and
  acquisition/retention artifacts. Use matching image evidence for brightness.
- Keep a known-good 0.2 artifact and independent original control available.
- Accept a fix only after the same scene/settings show the problem removed
  without sacrificing lock/continuity beyond the agreed recording tradeoff.

No controlled dual-board live run or causal fix is claimed during preparation.
The original USB identity was absent at preflight, and the new board's SD mount
was unavailable. Firmware images and per-device assignment are recorded beside
the study evidence; actual camera pixels stay out of the Git repository.
