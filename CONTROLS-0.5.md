# Button controls, periodic snapshots and RF level — 0.5.0-dev

## Everyday use

| Action | Result |
|---|---|
| Tap BOOT | Request one SD snapshot |
| Hold BOOT for about 1.3 seconds | Toggle periodic snapshots on/off |
| Tap LEFT / RIGHT | Previous / next channel |
| Hold LEFT for about 1.3 seconds | Toggle channel scanning |

The short action occurs on release. A long press never also triggers its short
action, and held keys do not repeat. Simultaneous-button chords are suppressed.
The buttons have a 30 ms debounce and a 1,200 ms hold threshold after debounce.
Use BOOT while the application is already running, not while resetting/powering
the chip into its bootloader.

The footer confirms SNAP REQUESTED, SAVED N, NO VIDEO TO SAVE, SD QUEUE FULL or
SD UNAVAILABLE as appropriate. Automatic recording shows its interval and
session save count after temporary notices expire; active I/O shows SAVING.
The existing video-lock/test label remains on a separate line.

## Set the interval

`REC EVERY 30` starts one snapshot every 30 seconds. Range: 10–3600 seconds.
`REC LIVE` starts sparse recording using that configured interval. `REC OFF`
stops new requests and drains queued work. A BOOT hold uses the same setting.
`REC LOG` retains the dedicated two-snapshots/s, five-Hz-preview mode; it has
no accidental button shortcut.

Power-up always starts with recording off and a 10-second sparse interval.
The setting lasts only for the current boot; no flash/NVS write is performed
during capture. A manual SNAP while auto recording is on does not postpone
the periodic deadline. Without recent valid video, a manual request displays
NO VIDEO TO SAVE and automatic opportunities are skipped without empty files.
The labelled synthetic pattern, when deliberately enabled for tests, remains
recordable and its PGM metadata marks it synthetic.

## RF display

The top band displays `RF -35 DBFS G50` (example), separate from video lock.
This is an uncalibrated receive-baseband AC power estimate, not antenna RSSI
in dBm, SNR, a range estimate or transmitter power. Noise and other signals in
the receive bandwidth contribute; a visible RF reading does not prove a video
signal exists. Changing manual gain changes this level; G50 identifies the
gain code so comparisons can be made at the same setting.

Every 250 ms the receiver measures up to 1,024 consecutive signed 10-bit I/Q
samples from its CPU-owned capture copy, subtracts the two channel means and
computes average I^2+Q^2. Full scale is 2*512^2. A 3/4 old + 1/4 new power
filter smooths the estimate; the existing integer log table converts it to
dBFS. Telemetry `rf_db10` reports tenths of a dBFS and `gain` gives the code.
Zero AC power is clamped to -99 dBFS; the screen displays whole dB values.

RF text redraws at most once per second, only if the text changes. It occupies
a cached 16-row text strip rather than forcing a full header/video redraw.
No samples are sent to the host for this measurement. Channel/gain retuning
resets the estimate; stale/no capture data displays RF WAITING.

## Verification

Host ASan/UBSan tests exercise short/long gestures, release suppression,
bounce, chords, timer wrap and IQ variance against an independent reference.
Existing DSP/vector tests and pinned SDK build/SRAM guards also pass.
Hardware observations and limits are recorded below as testing completes.


### Hardware observations

- Firmware flashed and application hash verified. SRAM guard boundaries:
  IRAM end 0x40812100, data end 0x408169ee, BSS end 0x4081ace8;
  the protected dump bank still begins at 0x40820000.
- At gain code 50, absent-video baseband level was approximately -52.4 dBFS.
  When video appeared it rose to approximately -0.3 dBFS; H/V lock and the
  normal preview returned. This is very high ADC level at that gain, not a
  calibrated RF measurement or proof of a particular antenna input power.
- REC EVERY 10 started the periodic scheduler. A manual SNAP between periodic
  deadlines did not postpone the next one. Initial no-video opportunities
  were skipped; live video appeared before the next deadline, which saved
  F0000043.PGM (pixel CRC32 25c2fe4b). Recording was then stopped. Device read-back verified the pixel CRC after
  the physical button test.
- REC EVERY 30 was accepted; REC EVERY 9 returned an error and left 30 seconds
  selected. The final setting was restored to 10 seconds with recording off.
- The user confirmed AUTO RECORD ON/OFF notices from physical BOOT holds and
  saw the expected no-video-lock state with the source off. Cached serial
  history also contains the physical SNAP request and REC LIVE/OFF actions.
  No-video requests incremented skipped without creating empty files.
- The RF value occupies its own cached text strip, with gain displayed. Live
  intervals during the opportunistic source burst reached 14.9 Hz preview;
  the interval spanning acquisition recorded relocks, while subsequent
  locked intervals recorded zero. This was not a matched performance study.

Evidence is in validation/ui-*. The first flash connection attempt did not
reach ROM mode; no flash write occurred. A repeated loader command was verified
before the successful update. No card formatting, deletion or overwrite was
performed. Calibration, PAL hardware, visual confirmation of live RF readout,
long-run button use and the earlier dark-picture concern remain unqualified.
