# Capture profiling candidate — 0.3.0-dev

This iteration preserves the 0.2 capture method, gain, line reconstruction,
display rate and pixels. It adds an internal-RAM copy of the 20 MS/s D2 FM
discriminator, selected by `HOT 1`; `HOT 0` uses the original flash version.
Both instantiate the same integer loop. Switching does not stop the capture
engine, retune or clear decoder state. The initial development default is HOT 1.

The status line now includes `hot`, `disc_us`, `sync_us` and `slice_us`.
Times are per reporting interval, derived from cycle counts at the fixed
240 MHz CPU clock, and include preemption. They subdivide DSP time and are
not independent CPU utilization percentages. An interval spanning a HOT
transition must be discarded from A/B comparisons.

## Completed checks

- Independent wrapped-phase reference test: both paths and dispatch match over
  zero, all-one and pseudorandom words, shifts 0–4 and three block sizes.
  AddressSanitizer/UndefinedBehaviorSanitizer passed.
- Existing three host test methods passed, including PAL/NTSC VFM, GFSK,
  colour vectors, spectrum and generated tables.
- Pinned ESP-IDF build passed without compiler warnings; SRAM guards passed.
  `_iram_end=0x40811f80`, `_data_end=0x4081683a`, `_bss_end=0x4081a978`;
  protected capture SRAM begins at `0x40820000`.
- Symbol placement verified: `vf_disc_42_hot` at `0x4080319a`, original
  `vf_disc_42` at `0x420145a6`; both functions are 192 bytes.
- Candidate flashed through software DFU; written-data hash verified.
- Two no-transmitter DMBENCH invocations measured original/RAM discriminator
  cycles per input sample as 7.46/7.04 and 7.27/7.00. These are short microbenchmarks,
  sensitive to cache state and interrupts, not proof of a live capture improvement.
- Timed HOT switching through the existing serial portal was verified, without
  resetting H/V state or opening a competing USB reader.

## Still needed

A controlled live A/B burst and visual comparison. Do not compare unlabelled
no-signal coverage against locked video. Keep the source power and placement
unchanged, discard startup and transition intervals, and report lock/relocks,
accepted lines, capture duty, LCD rate and memory along with the DSP phases.
The user must explicitly power the drone for a short burst and switch it off
promptly afterwards. No claim of higher range, lower end-to-end latency or
gap-free capture is made.

SD logging is not enabled or implemented here. See SD-RECORDING.md for the
proposed LIVE/sparse snapshot and LOG/slower preview modes and preservation
of the installed card's existing files.
