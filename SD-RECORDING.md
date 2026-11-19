# SD recording design — initial proposal

Superseded by [SD-LOGGING.md](SD-LOGGING.md): the tested prototype uses a
10-second sparse interval and a 2 snapshots/s log target, with recording off
by default. The rates below were initial proposals, not validated capabilities.

The user confirmed an installed card and requires preservation of existing files.
Do not format, repair, delete or overwrite. Create each recording with exclusive
creation under a new, uniquely named path; treat a name collision as retry/error.
Mount failure must leave storage unavailable, not trigger format or repair.

## Recommended modes

| Mode | LCD target | Recording | Starting rate, subject to measurement |
|---|---:|---|---:|
| LIVE | 15 Hz | Off by default; optional sparse snapshots | One snapshot every 2 seconds |
| LOG | 2–5 Hz preview | Timestamped grayscale image sequence | 5 snapshots/s initially |

In either mode, capture remains the priority. A user-triggered one-shot snapshot
is also useful. Do not synchronously write a card from the capture loop.
Switching mode changes display/recording budgets, not the RF sample rate.
Explicit start/stop avoids surprising writes; show recording state and drops.
Rates above these starting values require measurements on the actual card.

## Payload and bus budget

Store native 128-pixel-wide 8-bit luminance, before RGB666 expansion. NTSC is
128 x 240 = 30,720 bytes/image; PAL is 128 x 288 = 36,864. Payload rates:

| Setting | NTSC | PAL |
|---|---:|---:|
| One image every 2 seconds | 15,360 B/s | 18,432 B/s |
| 5 images/s | 153,600 B/s | 184,320 B/s |
| 15 images/s | 460,800 B/s | 552,960 B/s |

These exclude headers, row metadata, FAT and SPI protocol overhead. The LCD
already sends 3,456,000 B/s at 15 Hz. Its 40 MHz SPI clock offers 5 MB/s
theoretical throughput, while the SD device may use a lower clock. Lowering
the preview to 5 Hz reduces LCD payload to 1,152,000 B/s. Different SPI device
clocks mean payload rates alone cannot predict bus utilization.

The image currently combines lines received at different times; a screen refresh
is not a complete new camera frame. Record frequency, standard, monotonic
timestamp, image sequence, lock flags and per-row age/validity so replay exposes
stale or missing lines. Do not label the log as full-rate, complete camera video.
Initially use a versioned grayscale record format with length and CRC, plus a
host export tool for PGM/image sequences. Avoid on-device JPEG/H.264 work.

## Buffering and ownership

Use a fixed PSRAM allocation, initially eight slots (under 320 KiB including
PAL pixels and row metadata), with FREE -> FILLING -> READY -> WRITING -> FREE
ownership. Allocation happens at startup, not per image. A full queue drops the
new recording opportunity; it never waits in capture. Track queue high-water,
dropped images, write duration/maxima, errors and last saved sequence.

Copy rows only with a short, safe ownership protocol; do not hold a critical
section during a whole PSRAM image copy. Account for the copy's CPU/cache cost.
Writer buffers must remain immutable until the write completes. Reserve
internal DMA bounce buffers within the existing ~40 KB internal-heap budget;
PSRAM capacity does not solve internal-memory exhaustion.

## Shared SPI and storage

LCD and SD share GPIO6 SCLK / GPIO7 MOSI; SD adds GPIO5 MISO and GPIO9 CS.
The existing LCD driver sets MISO unused and does not mount a card. Card startup
on a shared SPI bus must precede other-device traffic; provide an explicit boot
mount attempt, with both chip selects initially inactive. Do not hot-initialize
a previously uninitialized card behind an active LCD without a validated sequence.

One writer task runs below capture priority. Integrate write opportunities at
LCD-frame boundaries; low task priority alone cannot prevent an SD transaction
from delaying the higher-priority LCD on their shared bus. Bound application
write chunks (start at 4–8 KiB), then measure actual card-driver bus occupancy:
small fwrite calls do not guarantee bounded card busy times. Avoid filesystem
access from LCD callbacks or interrupts.

Use a reusable file buffer and preallocated/rotated segments where supported;
choose segment size after capacity checks. Periodic sync and clean stop balance
data retention with latency. A scanner can recover complete CRC-checked records
from an interrupted final segment, but FAT metadata can still be lost on sudden
power removal. Never autoformat or overwrite existing recordings. Stop logging
on low space or I/O error and keep live reception running.

## Acceptance gates

First test without RF: mount/no-card behavior, synthetic pattern replay,
queue overflow, slow writes, stop/drain, full card and interrupted records.
Then compare LIVE, LIVE+snapshots and LOG using the same short video burst.
Report duty, lines/s, H/V lock, relocks, LCD rate, queue/drop counts, heap and
write-latency distribution. For LIVE+snapshots, an initial acceptance target is
no more than 2 percentage points less capture coverage and 5% less LCD refresh
than LIVE alone; these are targets, not measured guarantees. If the card cannot
meet them, restrict recording to LOG or user-triggered snapshots.

SDK implementation references (also available in the pinned local ESP-IDF):
- https://docs.espressif.com/projects/esp-idf/en/latest/esp32c5/api-reference/peripherals/sdspi_share.html
- https://docs.espressif.com/projects/esp-idf/en/latest/esp32c5/api-reference/storage/fatfs.html
