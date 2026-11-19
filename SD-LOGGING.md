# SD snapshot logging — prototype 0.5.0-dev

This implements a first recorder on the Waveshare board's shared SPI bus.
It writes viewable grayscale PGM images rather than compressed video.
Recording is off at boot. Firmware never formats, repairs or deletes card
contents, and creates each new image exclusively under `/FPVLOG/Fxxxxxxx.PGM`.
Existing names are skipped, never truncated or overwritten. Startup reads
only directory metadata to choose the next number before capture starts. Do not remove
the card or power down while writes are outstanding.

## Commands

| Command | Behavior |
|---|---|
| `SDSTATUS` | Mount/readiness, mode, outstanding images, busy, saves/drops, errors, I/O timings, free space, last file and CRC |
| `SNAP` | Request one image when valid video or the explicitly enabled synthetic pattern is available |
| `REC LIVE` | Save at the configured sparse interval (10 seconds by default); target 15 Hz preview |
| `REC EVERY 30` | Set a 30-second interval and start sparse recording; range 10–3600 seconds |
| `REC LOG` | Target 2 snapshots/s and 5 Hz preview; achieved rate depends on card/display work |
| `REC OFF` | Stop new requests, drain queued images, restore 15 Hz preview |
| `SDVERIFY` | With recording stopped and the queue empty, read back the last completed image and verify its pixel CRC/size |
| `SDGET` | Diagnostic console only; export the recorder's last completed file, never arbitrary card files |

`mode=0/1/2` means off/live/log. `queued` counts all owned image buffers,
including one being written. Wait for `queued=0 busy=0` after REC OFF before
power removal, verification, console entry or DFU. Errors stop new recording;
inspect `err` before retrying. A stopped recorder drains existing queued images.
If no image is available, the opportunity is `skipped`, not a saved empty file.
Full queues increment `drop`; capture never waits for a recording buffer.
The UI says RECORDING while automatic recording is enabled; test data is
explicitly labelled TEST RECORDING.

## Buttons and screen

Tap BOOT to request one snapshot. Hold BOOT for about 1.3 seconds to toggle
periodic snapshots using the configured sparse interval. Tap LEFT/RIGHT to
change channels; hold LEFT to toggle scanning. The short action occurs on
release and is suppressed after a long action. Chords are ignored.

The footer shows the auto interval/save count, saving state and temporary
success/no-video/error feedback. Save counts are per boot, while filenames
continue after existing recordings. `REC EVERY N` settings last for the
current boot; no recording or interval setting is persisted to flash. Power-up
starts with recording off and a 10-second interval.

## Files and interpretation

PGM files contain 128 x 240 NTSC or 128 x 288 PAL 8-bit visible luminance.
The device maps its native video levels into 0–255 before writing; no RGB666
expansion or compression is recorded. PGM comments include version, receiver
frequency, standard, boot-relative monotonic time, synthetic marker, pixel CRC32,
per-row age in milliseconds and original decoder flags. Age 65535 means absent
or at least that old. Synthetic rows have age 0 and flags 0x80.

Images combine the most recent received rows from multiple fields/times.
They are snapshots of the reconstructed image, not guaranteed complete new
camera frames. Row timestamps describe individual copies; the whole image is
not latched atomically. Sudden power loss can leave a partial newest file or
lose FAT metadata even after earlier successful writes. Each completed image
is fsynced/closed, trading throughput for simpler initial recovery.

## Architecture and limits

- GPIO5 enables MISO; SD CS is GPIO9, LCD CS is GPIO8. SD starts at 10 MHz and
  is mounted before LCD SPI traffic, with formatting disabled.
- Four PSRAM image slots separate capture from filesystem work. Buffers are
  immutable while queued/writing; the display task copies rows with short
  critical sections. A fixed internal 4 KiB bounce buffer serves I/O.
- A priority-1 writer performs all card writes. The LCD's priority-2 task and
  writer explicitly share a binary semaphore; LCD holds it until its frame DMA completes.
  The writer releases it between 4 KiB application writes and yields each time.
  The gate deliberately has no priority inheritance, so waiting LCD work does
  not raise the polling SD writer above RF capture priority.
- Card busy times are not bounded by the application's write size. `io_max_us`
  measures the longest protected file operation, including open/sync/close.
  `last_us` includes scheduling/bus waits for the whole most recent image.
- A 2 MiB free-space reserve stops new writes. Actual free space is refreshed
  after completed files. Failed/partial new files are retained, never deleted
  automatically. There is no automatic format or filesystem repair path.
- No preallocation, segment rotation, JPEG, audio, timestamp RTC or automatic
  recording resume is implemented. High snapshot rates can add considerable
  filesystem overhead; prefer LIVE or one-shot snapshots until measured.
- Boot tries the installed filesystem. A mount failure disables storage and
  leaves the receiver running. No-card/removal/full-card and long-run tests
  require separate qualification; do not hot-swap during capture.

## Read back on workbench6

After `REC OFF`, wait for idle, issue `SDVERIFY` and confirm `verified=1` in
SDSTATUS. Then `CONSOLE` and run:

```sh
python3 /home/pi/fpv-c5-prototype/bench_sd_get.py --output /tmp/new-snapshot.pgm
```

The helper creates its output exclusively and validates dimensions, row metadata,
pixel length and CRC. Return to reception with `TV`. SDGET uses the existing
serial fan-out/portal, not a competing USB reader, and does not access other
card files. SDGET is a development diagnostic, not the recording data path.

See [SD-VALIDATION.md](SD-VALIDATION.md) for measured results and limitations.
