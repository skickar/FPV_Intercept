#!/usr/bin/env python3
"""Step the receiver through its channel table over USB, report level and
video lock per channel, and fetch decoded pictures with GRAB.

    fpv_scan.py PORT [--dwell S] [--out DIR] [--freq MHZ ...] [--grab-all]
                     [--test] [--settle S] [--pictures N] [--watch S]

With --watch the board's own scan runs for up to S seconds and pictures are
fetched as soon as a channel holds video lock.

One serial session does everything. Opening the port does not restart the
board. Pictures are written as raw PGM (the 128-sample lines the board holds)
and as a 640 x 480 PNG for viewing. Needs only pyserial.
"""
import argparse
import os
import re
import struct
import sys
import time
import zlib

import serial

HERE = os.path.dirname(os.path.abspath(__file__))


def channel_table():
    text = open(os.path.join(HERE, '..', 'main', 'fpv_channels.h')).read()
    return [(name, int(mhz)) for name, mhz in re.findall(r'\{"(\w+)",\s*(\d+)\}', text)]


def png(path, width, height, gray):
    def chunk(kind, data):
        body = kind + data
        return struct.pack('>I', len(data)) + body + struct.pack('>I', zlib.crc32(body))
    rows = b''.join(b'\x00' + bytes(gray[y * width:(y + 1) * width]) for y in range(height))
    with open(path, 'wb') as out:
        out.write(b'\x89PNG\r\n\x1a\n' + chunk(b'IHDR', struct.pack('>IIBBBBB', width, height, 8, 0, 0, 0, 0))
                  + chunk(b'IDAT', zlib.compress(rows, 6)) + chunk(b'IEND', b''))


def enlarge(pixels, width, height, out_w=640, out_h=480):
    """Linear interpolation to a 4:3 picture."""
    out = bytearray(out_w * out_h)
    xs = [(x * (width - 1) * 256) // (out_w - 1) for x in range(out_w)]
    for y in range(out_h):
        fy = (y * (height - 1) * 256) // (out_h - 1)
        y0, wy = fy >> 8, fy & 255
        y1 = min(y0 + 1, height - 1)
        a, b = pixels[y0 * width:(y0 + 1) * width], pixels[y1 * width:(y1 + 1) * width]
        line = [(a[i] * (256 - wy) + b[i] * wy) >> 8 for i in range(width)]
        base = y * out_w
        for x, fx in enumerate(xs):
            x0, wx = fx >> 8, fx & 255
            x1 = min(x0 + 1, width - 1)
            out[base + x] = (line[x0] * (256 - wx) + line[x1] * wx) >> 8
    return out


class Board:
    def __init__(self, port):
        # Opening the port must not restart the board. A restart through the
        # USB unit does not reset the radio, and when it catches the capture
        # engine at work the boot ROM then hangs in a watchdog loop until a
        # full reset (seen twice on 1 Dec 2026; `esptool --after
        # watchdog_reset` gets it out). The unit restarts the chip when RTS is
        # on with DTR off, so both go on before the port opens and RTS comes
        # off first, as the Anubis rig's script does.
        self.link = serial.Serial(port=None, baudrate=115200, timeout=0.05, write_timeout=1.0)
        self.link.dtr = True
        self.link.rts = True
        self.link.port = port
        self.link.open()
        self.link.rts = False
        self.link.dtr = False
        self.buffer = b''
        self.log = []

    def ready(self, seconds=6.0):
        """True once the receiver answers. It is normally already running;
        if it did restart, its banner is waited for."""
        end = time.monotonic() + 0.3
        while time.monotonic() < end:
            self.link.read(4096)                     # drop what was said before we came
        self.buffer = b''
        self.before = None
        for _ in range(2):
            self.send('STATUS')
            found = self.wait(r'^FPV (mhz=.*)$', 1.5)
            if found:
                self.before = dict(item.split('=') for item in found.group(1).split())
                return True
            if not self.wait(r'^FPV prototype', seconds):
                break
        return False

    def restore(self):
        """Leave the receiver as it was found: searching, or on its channel.
        The tools no longer restart it, so what they set would stay."""
        if not getattr(self, 'before', None):
            return
        self.send('MON OFF')
        if self.before.get('scan') == '1':
            self.send('SCAN')
        elif self.before.get('mhz', '').isdigit():
            self.send('FREQ ' + self.before['mhz'])

    def close(self):
        self.link.close()

    def send(self, command):
        self.link.write(command.encode() + b'\n')

    def line(self, deadline):
        """Next complete text line, or None at the deadline."""
        while True:
            cut = self.buffer.find(b'\n')
            if cut >= 0:
                text, self.buffer = self.buffer[:cut], self.buffer[cut + 1:]
                text = text.decode('utf-8', 'replace').strip('\r')
                self.log.append(text)
                return text
            if time.monotonic() > deadline:
                return None
            self.buffer += self.link.read(4096)

    def wait(self, pattern, seconds):
        deadline = time.monotonic() + seconds
        while True:
            text = self.line(deadline)
            if text is None:
                return None
            found = re.search(pattern, text)
            if found:
                return found

    def take(self, count, seconds):
        deadline = time.monotonic() + seconds
        while len(self.buffer) < count and time.monotonic() < deadline:
            self.buffer += self.link.read(4096)
        if len(self.buffer) < count:
            return None
        data, self.buffer = self.buffer[:count], self.buffer[count:]
        return data

    def status(self, mhz, seconds=2.0):
        self.send('STATUS')
        found = self.wait(r'^FPV (mhz=%u .*)$' % mhz, seconds)
        if not found:
            return None
        return {k: v for k, v in (item.split('=') for item in found.group(1).split())}

    def grab(self, seconds=12.0):
        self.send('GRAB')
        found = self.wait(r'^GRAB (\d+) (\d+) (\d+) (\d+) (\d) (\d) (\d+) (\d+) ([0-9a-f]{8})$|^GRAB ERROR (.*)$', 3.0)
        if not found or found.group(10):
            return None
        width, height, mhz, norm, valid, synthetic, stale, count = (int(found.group(i)) for i in range(1, 9))
        data = self.take(count, seconds)
        if data is None or '%08x' % zlib.crc32(data) != found.group(9):
            return None
        return dict(width=width, height=height, mhz=mhz, norm=norm, valid=valid, synthetic=synthetic, stale=stale, pixels=data)


    def scope(self, blocks=1, trigger='NOW', seconds=20.0):
        """What the decoder was given: one block of raw samples plus its
        frequency bins, or several blocks of bins with the samples lost
        between them. trigger NOW, RF (wait for a carrier) or LOCK."""
        self.send('SCOPE %u %s' % (blocks, trigger))
        names = 'blocks words bins mhz gain qs hlock vlock norm pol tip16 blank16 T16 pred16 lineno bytes'.split()
        found = self.wait(r'^SCOPE ((?:-?\d+ ){%u})([0-9a-f]{8})$|^SCOPE ERROR (.*)$' % len(names), seconds)
        if not found or found.group(3):
            self.send('SCOPE OFF')
            return None
        info = dict(zip(names, (int(v) for v in found.group(1).split())))
        data = self.take(info['bytes'], 12.0)
        if data is None or '%08x' % zlib.crc32(data) != found.group(2):
            return None
        info['data'] = data
        info['header'] = found.group(0)
        return info


def save(picture, folder, label):
    os.makedirs(folder, exist_ok=True)
    stem = os.path.join(folder, label)
    with open(stem + '.pgm', 'wb') as out:
        out.write(b'P5\n%d %d\n255\n' % (picture['width'], picture['height']) + picture['pixels'])
    png(stem + '.png', 640, 480, enlarge(picture['pixels'], picture['width'], picture['height']))
    return stem + '.png'


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument('port')
    parser.add_argument('--dwell', type=float, default=0.9, help='seconds on each channel before reading it')
    parser.add_argument('--settle', type=float, default=2.0, help='seconds on a channel before a picture is fetched')
    parser.add_argument('--out', default='grabs', help='folder for pictures')
    parser.add_argument('--freq', type=int, nargs='*', help='only these carriers, MHz')
    parser.add_argument('--grab-all', action='store_true', help='fetch a picture from every listed carrier, locked or not')
    parser.add_argument('--pictures', type=int, default=1, help='pictures per carrier')
    parser.add_argument('--test', action='store_true', help='fetch the built-in test bars first, to prove the path')
    parser.add_argument('--boot', type=float, default=4.0, help='seconds to wait for the board to start')
    parser.add_argument('--watch', type=float, default=0, help='let the board scan for this many seconds and fetch pictures at the first lock')
    args = parser.parse_args()

    board = Board(args.port)
    try:
        board.ready(args.boot)
        board.send('STOP')
        found = board.wait(r'^BOARD ', 0.1)
        board.send('BOARD')
        found = board.wait(r'^(BOARD .*)$', 2.0)
        print(found.group(1) if found else 'no BOARD reply', flush=True)

        if args.test:
            board.send('TEST ON')
            board.wait(r'^FPV TEST ON', 2.0)
            time.sleep(0.5)
            picture = board.grab()
            board.send('TEST OFF')
            board.wait(r'^FPV TEST OFF', 2.0)
            print('test picture:', save(picture, args.out, 'test-bars') if picture else 'FAILED', flush=True)

        if args.watch:
            board.send('SCAN')
            end = time.monotonic() + args.watch
            while time.monotonic() < end:
                found = board.wait(r'^FPV (mhz=.*)$', min(5.0, max(0.1, end - time.monotonic())))
                if not found:
                    continue
                report = dict(item.split('=') for item in found.group(1).split())
                if report['hlock'] != '1' or report['vlock'] != '1' or report['scan'] != '0':
                    continue
                mhz = int(report['mhz'])
                print('video lock on %u MHz, level %.1f dBFS, norm %s' % (mhz, int(report['rf_db10']) / 10, report['norm']), flush=True)
                time.sleep(args.settle)
                for index in range(args.pictures):
                    picture = board.grab()
                    label = 'watch-%u-%u' % (mhz, index)
                    print('picture %s %s' % (label, 'valid=%u stale_rows=%u -> %s' % (picture['valid'], picture['stale'], save(picture, args.out, label))
                                             if picture else 'FAILED'), flush=True)
                    time.sleep(1.0)
                return
            print('no video lock in %u s' % args.watch, flush=True)
            return

        table = channel_table()
        if args.freq:
            names = {mhz: name for name, mhz in table}
            table = [(names.get(mhz, 'custom'), mhz) for mhz in args.freq]
        results = []
        print('%-6s %5s %7s %5s %5s %5s %6s' % ('chan', 'MHz', 'dBFS', 'norm', 'hlock', 'vlock', 'sync'), flush=True)
        for name, mhz in table:
            board.send('FREQ %u' % mhz)
            time.sleep(args.dwell)
            board.status(mhz)            # closes the interval that began at the retune
            time.sleep(0.4)
            report = board.status(mhz)
            if not report:
                print('%-6s %5u  no reply' % (name, mhz), flush=True)
                continue
            row = dict(name=name, mhz=mhz, db=int(report['rf_db10']) / 10, norm=int(report['norm']),
                       hlock=int(report['hlock']), vlock=int(report['vlock']), sync=int(report['sync']), raw=report)
            results.append(row)
            print('%-6s %5u %7.1f %5u %5u %5u %6u' % (name, mhz, row['db'], row['norm'], row['hlock'], row['vlock'], row['sync']), flush=True)

        wanted = [r for r in results if args.grab_all or (r['hlock'] and r['vlock'])]
        for row in wanted:
            board.send('FREQ %u' % row['mhz'])
            time.sleep(args.settle)
            for index in range(args.pictures):
                picture = board.grab()
                report = board.status(row['mhz'])
                label = '%s-%u-%u' % (row['name'], row['mhz'], index)
                if picture:
                    print('picture %s valid=%u stale_rows=%u norm=%u -> %s' % (label, picture['valid'], picture['stale'], picture['norm'],
                                                                              save(picture, args.out, label)), flush=True)
                else:
                    print('picture %s FAILED' % label, flush=True)
                if report:
                    print('   ' + ' '.join('%s=%s' % (k, report[k]) for k in ('rf_db10', 'hlock', 'vlock', 'sync', 'lines', 'lost', 'duty_permille', 'internal')), flush=True)
                time.sleep(0.6)
        if not wanted:
            print('no channel held video lock', flush=True)
    finally:
        with open(os.path.join(args.out if os.path.isdir(args.out) else '.', 'fpv_scan.log'), 'w') as out:
            out.write('\n'.join(board.log) + '\n')
        if not args.watch:
            board.restore()
        board.close()


if __name__ == '__main__':
    main()
