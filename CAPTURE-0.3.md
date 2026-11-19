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

## Short live A/B result

The user powered the same Baby Ape at 5880 MHz NTSC for a bounded 10-second
recording and confirmed **"Picture stayed correct."** HOT 0 was selected before
power-on; the capture helper dispatched HOT 1 at 4.18 seconds, acknowledged by
the firmware without retuning. The interval containing that switch is excluded.
Two locked report intervals remain for each path:

| Metric | Original flash (HOT 0) | RAM candidate (HOT 1) |
|---|---:|---:|
| Capture coverage, median | 63.7% | 64.5% |
| Accepted active lines/s, median | 7,954 | 8,076.5 |
| LCD viewport refresh | 14.9 Hz | 14.9 Hz |
| Decoder relocks | 0 | 0 |
| Free internal memory | 40,183 bytes | 40,183 bytes |
| Free PSRAM | 8,322,312 bytes | 8,322,312 bytes |

This is a modest 0.8 percentage-point coverage increase and about 1.5% more
accepted lines in this short comparison. It is not a statistical significance
or calibrated RF/range/latency test. The first control interval started before
the monitor connected; all retained reports show H/V lock, but the monitor did
not observe the entire first interval. More repetitions would be needed to
establish how reproducible the small gain is. Keep HOT 0 available.

With the RAM path, median discriminator/sync/slice times per ~2-second interval
were 882,424 / 169,052 / 456,572 us. These suggest roughly 58% / 11% / 30% of
DSP wall time respectively. The decoder performs more blocks as coverage rises,
so phase time per wall-clock interval is not a fixed-work benchmark. Further
optimization should target the discriminator and slice loops before increasing
LCD rate or adding compression.

Raw records: `validation/decoder-live-ab.jsonl`; summary:
`validation/decoder-live-summary.json`. PAL, controlled weak-signal recovery,
long-run reliability and end-to-end latency remain untested in this iteration.

SD logging is not enabled or implemented here. See SD-RECORDING.md for the
proposed LIVE/sparse snapshot and LOG/slower preview modes and preservation
of the installed card's existing files.

Signal-removal checks earlier in this iteration (`decoder-signal-check.jsonl`)
showed cleared H/V lock, unchanged accepted-line count and stable memory. The
final signal check after the A/B run still reported locked video; it does not
verify transmitter power-off. No further powered test was requested, and the
user was reminded to disconnect the drone battery.
