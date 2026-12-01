#!/usr/bin/env python3
"""Test a video transmitter against the receiver: tune, watch the signal
report for a while, fetch what the decoder saw, and say what is right and
wrong with the signal.

    fpv_txtest.py PORT --freq 5800 [--seconds 15] [--norm auto|pal|ntsc]
                  [--gain auto|N] [--period 500] [--out DIR] [--reference FILE]
                  [--no-scope] [--wait-rf SECONDS]

Start it, then switch the transmitter on (or have it on already). It prints
one row for each report and a line for each change of carrier or lock, then a
list of PASS / WARN / FAIL lines. In DIR it leaves report.txt, summary.json,
sig.csv, events.log, the raw captures scope-1.bin and scope-64.bin, their
pictures scope-wave.svg and scope-raster.png, and picture.png when the decoder
held a picture. Exit code 0 without a FAIL, 1 with one, 2 when the board did
not answer.

Only one program can hold the port. Opening it does not restart the receiver.
Needs only pyserial. GUIDE.md explains every number.
"""
import argparse
import json
import math
import os
import re
import struct
import sys
import time
import zlib

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import fpv_scan  # noqa: E402

# What counts as good. Engineering judgement, from the decoder's own limits
# (GUIDE.md, "What the decoder needs from a source"); change them here.
LINE_NS = {1: 64000, 2: 63556}
LINE_TOLERANCE_NS = 40          # 0.06 %; the decoder itself follows 0.5 %
HSYNC_NS = (4400, 5000)         # 4.7 us nominal; the decoder takes 3.4 to 6.0
DEPTH_KHZ = (600, 2800)         # sync tip to blanking; 0.3 of the whole swing
CLIP_PM = 10
# Auto gain keeps the carrier's peak at or under PEAK_MAX and aims for
# PEAK_TARGET, in tenths of dBFS. Samples reach the rails near -3 dBFS, and a
# source with a strong copy of itself beats above its mean at sync tip and
# white, so the rails are hit there first. A gain code is worth one to two dB,
# and a reading taken while the receiver clips is too low to reckon with, so
# the gain comes down a few codes at a time and the level is read again
# (a single step of 8 from a clipping 50 landed at -21 dBFS on 1 Dec 2026).
PEAK_MAX, PEAK_TARGET = -60, -80
EDGE_PM = 5
SYNC_PM = (900, 600)            # lines with a measured sync pulse: pass, warn
JITTER_NS = (80, 250)


def parse(line):
    row = {}
    for item in line.split()[1:]:
        key, _, value = item.partition('=')
        try:
            row[key] = int(value)
        except ValueError:
            row[key] = value
    return row


def median(values):
    values = sorted(values)
    return values[len(values) // 2] if values else None


def show(row):
    parts = ['%7.1f s' % (row['t_ms'] / 1000), 'peak %5.1f dBFS' % (row['peak_db10'] / 10), 'clip %3u%%' % (row['clip_pm'] // 10),
             'carrier %3u%%' % (row['present_pm'] // 10)]
    if row['hlock']:
        parts.append('%s %s sync %3u%%' % ('H+V' if row['vlock'] else 'H  ', {1: 'PAL', 2: 'NTSC'}.get(row['norm'], '?'), row['sync_pm'] // 10))
    else:
        parts.append('no lock')
    parts.append('locks %u lost %u' % (row['locks'], row['losses']))
    if 'line_ns' in row:
        parts.append('line %.3f us  sync %.2f us  jitter %u ns' % (row['line_ns'] / 1000, row['hsync_ns'] / 1000, row['jitter_ns']))
        parts.append('tip %d blank %d kHz' % (row['tip_khz'], row['blank_khz']))
    if 'f_lo_khz' in row:
        parts.append('f %d..%d kHz edge %.1f%%' % (row['f_lo_khz'], row['f_hi_khz'], row['edge_pm'] / 10))
    if 'fields' in row:
        parts.append('fields %u (%u+%u) rejected %u' % (row['fields'], row['vs_first'], row['vs_second'], row['vs_reject']))
        if row.get('prog_lines'):
            parts.append('not interlaced, %u lines' % row['prog_lines'])
    if 'white_ire' in row:
        parts.append('black %d white %d IRE under %u%%' % (row['black_ire'], row['white_ire'], row['under_pm'] // 10))
    return '  '.join(parts)


def verdict(rows, norm_wanted):
    """PASS / WARN / FAIL lines from the reports taken with a carrier."""
    out = []

    def say(level, name, text):
        out.append((level, name, text))

    on = [r for r in rows if r['present_pm'] >= 500]
    if not on:
        say('FAIL', 'carrier', 'no carrier above about -40 dBFS in %u reports: wrong frequency, transmitter off, or too far away' % len(rows))
        return out
    present = median([r['present_pm'] for r in on])
    bursts = sum(r['bursts'] for r in rows)
    if present >= 995 and len(on) == len(rows):
        say('PASS', 'carrier', 'present all the time')
    else:
        say('WARN' if present >= 900 else 'FAIL', 'carrier',
            'present %u %% of the time in %u of %u reports, %u starts: the transmitter drops out' % (present // 10, len(on), len(rows), bursts))
    clip, peak = max(r['clip_pm'] for r in on), median([r['peak_db10'] for r in on])
    if clip > CLIP_PM:
        say('FAIL', 'level', 'the receiver is overloaded: %u %% of samples on the rails at gain %u (peak %.1f dBFS). Lower GAIN, move apart or attenuate'
            % (clip // 10, on[-1]['gain'], peak / 10))
    elif peak < -350:
        say('WARN', 'level', 'weak: peak %.1f dBFS at gain %u' % (peak / 10, on[-1]['gain']))
    else:
        say('PASS', 'level', 'peak %.1f dBFS at gain %u, not clipping' % (peak / 10, on[-1]['gain']))

    locked = [r for r in on if r['hlock'] and 'line_ns' in r]
    share, lost = 100 * len(locked) // len(on), sum(r['losses'] for r in on)
    seconds = sum(r['dt_ms'] for r in on) / 1000 or 1
    if not locked:
        say('FAIL', 'line lock', 'never locked at a report (%u short locks, %u lost): no sync pulses of 3.4 to 6 us one line apart, or they do not stay in place'
            % (sum(r['locks'] for r in on), lost))
        if any('f_lo_khz' in r for r in on):
            say('WARN', 'frequency range', 'frequencies seen from %d to %d kHz around the receiver' % (min(r['f_lo_khz'] for r in on if 'f_lo_khz' in r),
                                                                                                    max(r['f_hi_khz'] for r in on if 'f_hi_khz' in r)))
        return out
    sync = median([r['sync_pm'] for r in locked])
    text = 'locked in %u %% of reports, lost %u times in %.0f s (%.1f a second), %u %% of lines with a measured sync pulse' % (share, lost, seconds, lost / seconds, sync // 10)
    if share >= 95 and lost == 0 and sync >= SYNC_PM[0]:
        say('PASS', 'line lock', text)
    elif share >= 80 and lost / seconds < 0.2 and sync >= SYNC_PM[1]:
        say('WARN', 'line lock', text)
    else:
        say('FAIL', 'line lock', text + ': line starts jump by more than 0.6 us, or sync pulses are missing')

    norm = median([r['norm'] for r in locked])
    name = {1: 'PAL', 2: 'NTSC'}.get(norm, '?')
    if norm_wanted and norm != norm_wanted:
        say('FAIL', 'standard', 'decoded as %s' % name)
    line, nominal = median([r['line_ns'] for r in locked]), LINE_NS.get(norm, 64000)
    clamped = any(r['line_clamp'] for r in locked)
    text = 'line %.3f us, %+d ns from %s (%+.0f ppm)' % (line / 1000, line - nominal, name, (line - nominal) * 1e6 / nominal)
    say('FAIL' if clamped else 'PASS' if abs(line - nominal) <= LINE_TOLERANCE_NS else 'WARN', 'line period',
        text + (': at the 0.5 % limit of what the decoder follows' if clamped else ''))
    width = median([r['hsync_ns'] for r in locked if r['hs']])
    if width is None:
        say('FAIL', 'sync width', 'no pulses of line-sync length measured')
    else:
        say('PASS' if HSYNC_NS[0] <= width <= HSYNC_NS[1] else 'WARN', 'sync width', 'line sync %.2f us (4.7 is standard; the decoder takes 3.4 to 6.0)' % (width / 1000))
    jitter = median([r['jitter_ns'] for r in locked if r['hs']])
    if jitter is not None:
        say('PASS' if jitter <= JITTER_NS[0] else 'WARN' if jitter <= JITTER_NS[1] else 'FAIL', 'line jitter',
            '%u ns between line starts (the receiver alone reads about 30)' % jitter)
    odd = sum(r['odd'] for r in locked)
    pulses = sum(r['hs'] + r['eq'] + r['broad'] + r['odd'] for r in locked) or 1
    if odd * 10 > pulses:
        say('WARN', 'pulses', '%u %% of the pulses below sync level are neither line sync, equalising nor broad: picture reaching sync level, or a folded frequency'
            % (100 * odd // pulses))

    depth = median([r['depth_khz'] for r in locked])
    edge = max(r['edge_pm'] for r in locked if 'edge_pm' in r)
    low, high = min(r['f_lo_khz'] for r in locked), max(r['f_hi_khz'] for r in locked)
    tip, blank = median([r['tip_khz'] for r in locked]), median([r['blank_khz'] for r in locked])
    pol = locked[-1].get('pol')
    text = 'sync tip %d kHz, blanking %d kHz (%d apart, sync at the %s end), frequencies %d to %d kHz around the receiver, %.1f %% at the edge' % (
        tip, blank, depth, 'low' if pol == 'L' else 'high', low, high, edge / 10)
    if edge > EDGE_PM:
        say('FAIL', 'frequency range', text + ': the swing does not fit in the 10 MHz the decoder can tell apart. Whole swing is about %d kHz; lower the deviation, or move FREQ by %+d MHz'
            % (depth * 10 // 3, round((low + high) / 2000)))
    elif not DEPTH_KHZ[0] <= depth <= DEPTH_KHZ[1]:
        say('WARN', 'frequency range', text + ': whole swing about %d kHz' % (depth * 10 // 3))
    else:
        say('PASS', 'frequency range', text)

    vlocked = [r for r in locked if r['vlock']]
    fields, rejects = sum(r['fields'] for r in locked), sum(r['vs_reject'] for r in locked)
    first, second = sum(r['vs_first'] for r in locked), sum(r['vs_second'] for r in locked)
    broad = sum(r['broad'] for r in locked)
    text = '%u fields taken in %.0f s (%u of the first kind, %u of the second), %u passed over' % (fields, seconds, first, second, rejects)
    equal = median([r.get('prog_lines', 0) for r in vlocked]) if vlocked else 0
    if not vlocked or not fields:
        say('FAIL', 'vertical sync', text + ('; no broad pulses seen: the source sends no vertical sync the decoder can find' if not broad
                                             else '; %u broad pulses seen, but no vertical lock' % broad))
    elif rejects > max(2, fields // 10):
        say('FAIL', 'vertical sync', text + ': vertical sync keeps arriving at the wrong line count. The field is not 312.5 (PAL) or 262.5 (NTSC) lines long'
            + ('' if any('prog_lines' in r for r in locked) else ', and this receiver build does not follow equal fields'))
    elif equal:
        say('PASS', 'vertical sync', text + ': not interlaced, every field %u lines; the receiver follows it' % equal)
    elif not first or not second:
        say('WARN', 'vertical sync', text + ': only one kind of field, so the source is not interlaced')
    else:
        say('PASS', 'vertical sync', text)

    levels = [r for r in vlocked if 'white_ire' in r]
    if levels:
        black, white = median([r['black_ire'] for r in levels]), median([r['white_ire'] for r in levels])
        under, over = max(r['under_pm'] for r in levels), max(r['over_pm'] for r in levels)
        text = 'black %d IRE, white %d IRE, %.1f %% of points below black, %.1f %% clipped white' % (black, white, under / 10, over / 10)
        bad = under > 30 or over > 10
        say('FAIL' if bad else 'PASS' if -8 <= black <= 15 and 70 <= white <= 108 else 'WARN', 'picture levels',
            text + (': white folding over to black, or sync level inside the picture' if under > 30 else ''))
    else:
        say('WARN', 'picture levels', 'not measured: they need vertical lock')
    return out


def rgb_png(path, width, height, rgb):
    def chunk(kind, data):
        body = kind + data
        return struct.pack('>I', len(data)) + body + struct.pack('>I', zlib.crc32(body))
    rows = b''.join(b'\x00' + bytes(rgb[y * width * 3:(y + 1) * width * 3]) for y in range(height))
    with open(path, 'wb') as out:
        out.write(b'\x89PNG\r\n\x1a\n' + chunk(b'IHDR', struct.pack('>IIBBBBB', width, height, 8, 2, 0, 0, 0))
                  + chunk(b'IDAT', zlib.compress(rows, 6)) + chunk(b'IEND', b''))


def raster(scope, path):
    """The blocks of a long capture folded at the line period: one row a line,
    sync and blanking included, two points a bin. Lost samples are blue."""
    bins, blocks = scope['bins'], scope['blocks']
    period = scope['T16'] / 65536 if scope['hlock'] and scope['T16'] else 320.0
    values, starts, at = [], [], 0
    for k in range(blocks):
        gap, = struct.unpack_from('<I', scope['data'], k * (4 + 2 * bins))
        if k:
            at += gap / 4
        block = struct.unpack_from('<%uh' % bins, scope['data'], k * (4 + 2 * bins) + 4)
        starts.append(at)
        values.append(block)
        at += bins
    flat = sorted(v for block in values for v in block[::7])
    low, high = flat[len(flat) // 100], flat[-len(flat) // 100 - 1]
    if scope['pol'] > 0:                 # sync tip dark whichever way the device counts
        low, high = high, low
    span = (high - low) or 1
    lines, width = int(at / period) + 1, 640
    rgb = bytearray(b'\x10\x20\x70' * (width * lines))
    for start, block in zip(starts, values):
        for b, v in enumerate(block):
            t = start + b
            y = int(t / period)
            x = int((t - y * period) * width / period)
            g = max(0, min(255, int((v - low) * 255 / span)))
            for xx in (x, x + 1):
                if xx < width:
                    rgb[(y * width + xx) * 3:(y * width + xx) * 3 + 3] = bytes((g, g, g))
    rgb_png(path, width, lines, rgb)
    return lines, period * 0.2


def wave(scope, path):
    """Frequency against time for one block, from the raw samples at full rate."""
    words = struct.unpack_from('<%uI' % scope['words'], scope['data'], 0)
    iq = [complex(((w & 1023) ^ 512) - 512, -((((w >> 10) & 1023) ^ 512) - 512)) for w in words]
    f = [math.atan2((b * a.conjugate()).imag, (b * a.conjugate()).real) * 20e6 / (2 * math.pi) / 1e6 for a, b in zip(iq, iq[1:])]
    smooth = [sum(f[i:i + 4]) / 4 for i in range(0, len(f) - 4, 2)]            # 0.2 us mean, every 0.1 us
    amplitude = sum(abs(z) for z in iq) / len(iq)
    w, h, left, top = 1640, 420, 60, 20
    def x(i): return left + i * (w - left - 10) / len(smooth)
    def y(mhz): return top + (10 - mhz) * (h - top - 30) / 20
    out = ['<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 %u %u" font-family="monospace" font-size="11">' % (w, h),
           '<rect width="100%" height="100%" fill="white"/>']
    for mhz in range(-10, 11, 5):
        out.append('<line x1="%u" y1="%.1f" x2="%u" y2="%.1f" stroke="%s"/><text x="4" y="%.1f">%+d MHz</text>'
                   % (left, y(mhz), w - 10, y(mhz), '#c00' if abs(mhz) == 5 else '#ccc', y(mhz) + 4, mhz))
    for us in range(0, 410, 64):
        out.append('<text x="%.1f" y="%u">%u us</text>' % (x(us * 10), h - 8, us))
    if scope['hlock']:
        for name, level in (('sync tip', scope['tip16']), ('blanking', scope['blank16'])):
            mhz = -scope['pol'] * level * 625 / 512 / 1000
            out.append('<line x1="%u" y1="%.1f" x2="%u" y2="%.1f" stroke="#08c" stroke-dasharray="4 3"/><text x="%u" y="%.1f" fill="#08c">%s</text>'
                       % (left, y(mhz), w - 10, y(mhz), w - 90, y(mhz) - 3, name))
    out.append('<polyline fill="none" stroke="black" stroke-width="0.6" points="%s"/>' % ' '.join('%.1f,%.1f' % (x(i), y(v)) for i, v in enumerate(smooth)))
    out.append('<text x="%u" y="14">%u MHz, gain %u: frequency against the receiver\'s own, one block of 410 us. Red: the +-5 MHz the decoder can tell apart. Amplitude %.0f of 511.</text>'
               % (left, scope['mhz'], scope['gain'], amplitude))
    out.append('</svg>')
    with open(path, 'w') as handle:
        handle.write('\n'.join(out))
    ordered = sorted(smooth)
    return ordered[len(ordered) // 100], ordered[-len(ordered) // 100 - 1], amplitude


def reference(picture, path):
    """Correlation of the fetched picture with a reference image, over small shifts."""
    try:
        from PIL import Image
        image = Image.open(path).convert('L').resize((picture['width'], picture['height']))
        ref = image.tobytes()
    except ImportError:
        data = open(path, 'rb').read()
        found = re.match(rb'P5\s+(\d+)\s+(\d+)\s+255\s', data)
        if not found:
            return None
        rw, rh, body = int(found.group(1)), int(found.group(2)), data[found.end():]
        ref = bytes(body[(y * rh // picture['height']) * rw + x * rw // picture['width']] for y in range(picture['height']) for x in range(picture['width']))
    w, h, got = picture['width'], picture['height'], picture['pixels']
    best = (0.0, 0, 0)
    for dy in range(-12, 13, 3):
        for dx in range(-8, 9, 2):
            n = sa = sb = saa = sbb = sab = 0
            for yy in range(max(0, dy), min(h, h + dy), 4):
                a = got[yy * w + max(0, dx):yy * w + min(w, w + dx):2]
                b = ref[(yy - dy) * w + max(0, dx) - dx:(yy - dy) * w + min(w, w + dx) - dx:2]
                n += len(a); sa += sum(a); sb += sum(b)
                saa += sum(v * v for v in a); sbb += sum(v * v for v in b); sab += sum(p * q for p, q in zip(a, b))
            va, vb = saa - sa * sa / n, sbb - sb * sb / n
            r = (sab - sa * sb / n) / (va * vb) ** 0.5 if va > 0 and vb > 0 else 0.0
            if abs(r) > abs(best[0]):
                best = (r, dx, dy)
    return best


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument('port')
    parser.add_argument('--freq', type=int, required=True, help='video carrier, MHz')
    parser.add_argument('--seconds', type=float, default=15, help='how long to watch')
    parser.add_argument('--norm', choices=['auto', 'pal', 'ntsc'], default='auto')
    parser.add_argument('--gain', default='auto', help='receiver gain code, or auto: step down from 50 while it clips')
    parser.add_argument('--period', type=int, default=500, help='milliseconds between reports')
    parser.add_argument('--out', default='txtest', help='folder for the results')
    parser.add_argument('--reference', help='the picture the transmitter sends, to compare with what arrives')
    parser.add_argument('--no-scope', action='store_true', help='skip the raw captures')
    parser.add_argument('--wait-rf', type=float, default=0, help='wait up to this long for a carrier before the watch starts')
    parser.add_argument('--stay', action='store_true', help='leave the receiver on this frequency instead of putting it back as it was found')
    args = parser.parse_args()
    os.makedirs(args.out, exist_ok=True)
    report, events, rows = [], [], []

    def note(text=''):
        print(text, flush=True)
        report.append(text)

    board = fpv_scan.Board(args.port)
    try:
        if not board.ready(6.0):
            print('the receiver does not answer on %s. If it prints only "ESP-ROM" lines it hangs in its boot ROM: GUIDE.md, "When the board does not start"' % args.port)
            return 2
        gain = 50 if args.gain == 'auto' else int(args.gain)
        for command in ('STOP', 'NORM %u' % ['auto', 'pal', 'ntsc'].index(args.norm), 'GAIN %u' % gain, 'FREQ %u' % args.freq, 'MON %u' % args.period):
            board.send(command)
            time.sleep(0.25)
        note('receiver on %s: %u MHz, gain %u, a report every %u ms' % (args.port, args.freq, gain, args.period))

        def next_report(seconds):
            end = time.monotonic() + seconds
            while time.monotonic() < end:
                text = board.line(time.monotonic() + 0.3)
                if not text:
                    continue
                if text.startswith('EVT '):
                    events.append(text)
                    print('    ' + text, flush=True)
                elif text.startswith('SIG ') and 'present_pm=' in text:
                    row = parse(text)
                    if row.get('mhz') == args.freq:
                        return row
            return None

        next_report(3.0)                                  # the first one spans the retune
        if args.wait_rf:
            note('waiting up to %.0f s for a carrier' % args.wait_rf)
            end = time.monotonic() + args.wait_rf
            while time.monotonic() < end:
                row = next_report(2.0)
                if row and row['present_pm'] >= 500:
                    break
        if args.gain == 'auto':
            for _ in range(10):
                seen = [r for r in (next_report(2.5) for _ in range(3)) if r and r['present_pm'] >= 500]
                if not seen:
                    break
                clip, peak = max(r['clip_pm'] for r in seen), max(r['peak_db10'] for r in seen)
                if (clip <= CLIP_PM and peak <= PEAK_MAX) or gain <= 6:
                    break
                gain = max(6, gain - (4 if clip > CLIP_PM else min(3, max(1, round((peak - PEAK_TARGET) / 15)))))
                board.send('GAIN %u' % gain)
                next_report(3.0)
            note('gain %u%s' % (gain, '' if gain == 50 else ' (stepped down from 50: the carrier was within 6 dB of full scale, or clipping)'))
        events.clear()
        end = time.monotonic() + args.seconds
        while time.monotonic() < end:
            row = next_report(min(3.0, max(0.5, end - time.monotonic())))
            if row:
                rows.append(row)
                print(show(row), flush=True)
        if not rows:
            print('no reports from the receiver: is it the build with SIG and MON?')
            return 2

        summary = {'port': args.port, 'mhz': args.freq, 'gain': gain, 'reports': len(rows), 'files': {}}
        if not args.no_scope:
            board.send('MON OFF')
            time.sleep(0.3)
            trigger = 'RF' if rows[-1]['present_pm'] >= 500 else 'NOW'
            one = board.scope(1, trigger, 8.0)
            if one:
                open(os.path.join(args.out, 'scope-1.bin'), 'wb').write(one['header'].encode() + b'\n' + one['data'])
                low, high, amplitude = wave(one, os.path.join(args.out, 'scope-wave.svg'))
                note('one block at full rate: frequency %.2f to %.2f MHz around the receiver (1 %% and 99 %% points), amplitude %.0f of 511 -> scope-wave.svg' % (low, high, amplitude))
                summary['full_rate_mhz'] = [round(low, 2), round(high, 2)]
                summary['files']['wave'] = 'scope-wave.svg'
            many = board.scope(64, trigger, 8.0)
            if many:
                open(os.path.join(args.out, 'scope-64.bin'), 'wb').write(many['header'].encode() + b'\n' + many['data'])
                lines, line_us = raster(many, os.path.join(args.out, 'scope-raster.png'))
                note('64 blocks folded at %.3f us a line: %u lines -> scope-raster.png (sync at the left when the line period is right; blue is lost samples)' % (line_us, lines))
                summary['files']['raster'] = 'scope-raster.png'
            if not one or not many:
                note('a scope capture did not arrive')
        if rows[-1]['vlock'] or any(r['vlock'] for r in rows[-4:]):
            picture = board.grab()
            if picture:
                fpv_scan.save(picture, args.out, 'picture')
                note('picture fetched: %s, %u of %u rows older than half a second -> picture.png' % ('fresh' if picture['valid'] else 'not a fresh locked picture', picture['stale'], picture['height']))
                summary['files']['picture'] = 'picture.png'
                summary['picture_valid'] = bool(picture['valid'])
                if args.reference:
                    best = reference(picture, args.reference)
                    if best:
                        note('against %s: correlation %+.2f at a shift of %d points and %d rows (+1 the picture, -1 black and white exchanged, 0 nothing)' % (args.reference, *best))
                        summary['reference'] = {'correlation': round(best[0], 3), 'dx': best[1], 'dy': best[2]}
        else:
            note('no picture fetched: the decoder did not hold vertical lock at the end')

        lines = verdict(rows, {'auto': 0, 'pal': 1, 'ntsc': 2}[args.norm])
        if 'reference' in summary:
            r = summary['reference']['correlation']
            lines.append(('PASS' if r > 0.6 else 'FAIL', 'picture', 'correlation with the reference %+.2f' % r))
        note()
        for level, name, text in lines:
            note('%-4s %-16s %s' % (level, name, text))
        summary['checks'] = [{'result': level, 'check': name, 'text': text} for level, name, text in lines]
        summary['result'] = 'FAIL' if any(level == 'FAIL' for level, _, _ in lines) else 'PASS'
        note()
        note('RESULT %s' % summary['result'])
        keys = sorted({key for row in rows for key in row}, key=lambda k: (k not in rows[0], k))
        with open(os.path.join(args.out, 'sig.csv'), 'w') as out:
            out.write(','.join(keys) + '\n')
            for row in rows:
                out.write(','.join(str(row.get(key, '')) for key in keys) + '\n')
        open(os.path.join(args.out, 'events.log'), 'w').write('\n'.join(events) + '\n')
        open(os.path.join(args.out, 'report.txt'), 'w').write('\n'.join(report) + '\n')
        json.dump(summary, open(os.path.join(args.out, 'summary.json'), 'w'), indent=1)
        board.send('MON OFF')
        return 1 if summary['result'] == 'FAIL' else 0
    finally:
        if not args.stay:
            board.restore()
        board.close()


if __name__ == '__main__':
    sys.exit(main())
