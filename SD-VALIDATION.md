# SD snapshot validation — prototype 0.4.0-dev

## Outcome

The installed filesystem mounted without formatting. New synthetic and real
NTSC grayscale PGM images were saved under `/FPVLOG`, and device read-back plus
host export verified their pixel CRCs and sizes. The board is left on 5880 MHz
with recording off, synthetic output off, scan off and no video source required.
This is a working snapshot prototype, not a zero-impact continuous recorder.

The conservative defaults are one snapshot every 10 seconds in REC LIVE, and
a target of two snapshots/s with a 5 Hz preview in REC LOG. SNAP requests one
image. Recording is off at boot and after this test. Existing files are never
formatted, truncated, overwritten, repaired or deleted by the recorder.

## Functional checks

- Cross-build passed with the pinned ESP-IDF and protected RF SRAM assertions.
- Host pixel/discriminator/PGM tests passed with ASan/UBSan; the existing three
  DSP/vector/table test methods passed.
- Application flashed and written-data hash verified.
- Four fixed PSRAM image slots and a 4 KiB internal I/O buffer were allocated.
  Idle internal heap settled at 29,035 bytes; PSRAM free was 8,160,180 bytes.
  Normal capture allocations still succeeded. No progressive memory loss was
  observed in these short tests.
- A synthetic 128 x 240 image was exported from the card, checked against all
  expected grayscale bar pixels on the host, and rendered for visual inspection.
  Its CRC32 was `22fd9749`.
- A restart retained the earlier recording; the next write chose the next
  unused filename. The final startup directory scan chose F0000042.PGM after
  F0000041.PGM, without opening or modifying existing image contents.
- REC OFF drained queued work. Verification succeeded only after writing was
  idle. Console export was performed with capture stopped, then TV restored
  normal reception. The final state has mode=0, queued=0, busy=0, test=0.

## Timing and recording modes

The original two-second sparse interval and higher log target produced too much
capture contention. The implementation now uses a non-inheriting binary SPI
gate: an LCD waiting for SD cannot boost the polling SD writer above capture
priority. Application writes release that gate between 4 KiB chunks.

In the revised synthetic mode run, five sparse-mode report intervals averaged
78.22% RF capture coverage across approximately 10 seconds including one save.
The clean no-signal/test-pattern baseline interval was 79.2%; an earlier longer
baseline was 79.2–79.3%. The immediate baseline recording also contains a user
video burst and signal removal, so those contaminated intervals are excluded.
This suggests roughly one percentage point average cost for that sparse window,
but one save and one clean immediate control interval are insufficient to
establish a reliable impact bound. These are synthetic-display measurements,
not matched live RF quality/range/latency tests.

Stable REC LOG intervals saved four images per ~2 seconds (2 snapshots/s),
with 4.9 Hz preview and median 70.4% capture coverage in the no-signal/synthetic
workload. The image queue high-water was one in that run, with no recording
drops or storage errors. Dedicated log mode intentionally spends more time on
storage; do not interpret its lower capture coverage as free recording.

The first implementation held SPI across filename collision checks. Startup
now scans directory metadata before capture, and any subsequent collision
releases the gate before retrying. After this fix the measured first save's
maximum protected I/O operation was 19,432 us versus the prior 97,448 us. Its
whole-image completion time, including CPU/LCD scheduling waits, was 669,291 us.
Neither value is a worst-case card guarantee. The final scan-only fix was
separately tested with synthetic write/read-back; the mode-rate and live runs
preceded it and use the same image/DSP/recording pipeline.

## Real camera snapshot and reported quality concern

With automatic recording disabled, a bounded six-second recording took one
snapshot of the user's existing 5880 MHz NTSC source. The saved image was
`/FPVLOG/F0000041.PGM`, 31,978 bytes including metadata, pixel CRC32 `30f7d2ce`.
Device read-back and host export both verified it. All 240 reconstructed rows
were present, with recorded row ages 6–95 ms (median 14 ms). The image was
visually inspected. It remains a reconstructed combination of rows from
different fields/times, not an atomically captured complete camera frame.

The three live reporting intervals measured 61.0%, 61.6% and 63.5% capture
coverage, with 14.4–14.9 Hz LCD refresh and zero decoder relocks. The snapshot
took 723,894 us including scheduling waits. The first two intervals include
its write; the third follows it. No independent matched off/on latency or
brightness test was performed, so the measurements describe a short example,
not a guaranteed impact or a proof of image-quality equivalence.

During development the user reported a dark/poor recognizable camera scene,
then said it looked better after recording and synthetic test output were
disabled. The cause was not isolated by matched images. Do not dismiss this
as a test-pattern observation or claim the visual regression is fully fixed.
Automatic recording remains off; manual snapshots/sparse mode are the cautious
starting point pending repeatable visual checks. The actual camera PGM/PNG
is kept in local user-facing outputs and is not committed to this repository.

## Remaining qualification

No-card/mount failure, physical removal, full-card behavior, forced queue
overflow, interrupted FAT writes, PAL hardware, long-duration recording and
matched live comparisons across all modes remain untested. The implementation
contains guards for these conditions but they are not substitutes for tests.
Do not deliberately interrupt card power during writes containing user data.

Evidence: `validation/sd-*.jsonl`, `validation/sd-summary.json` and
`validation/sd-host-tests.txt`. Serial captures with a prefixed debug-stop JSON
object were normalized into one JSON object per line without dropping events.
