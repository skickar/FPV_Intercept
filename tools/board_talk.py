#!/usr/bin/env python3
"""Send newline-terminated commands to the board's USB console and print replies.

    board_talk.py PORT [--listen SECONDS] [--gap SECONDS] [COMMAND ...]

Opens the port in the order of control lines that does not restart the board,
and never flushes (a firmware that is not reading must not hang the host). Works with the receiver and with tests/bringup.
"""
import argparse
import sys
import time

import serial


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument('port')
    parser.add_argument('commands', nargs='*')
    parser.add_argument('--listen', type=float, default=2.0, help='seconds to listen after the last command')
    parser.add_argument('--gap', type=float, default=0.6, help='seconds to listen after each command')
    args = parser.parse_args()
    # No restart on opening: see tools/fpv_scan.py.
    link = serial.Serial(port=None, baudrate=115200, timeout=0.05, write_timeout=1.0)
    link.dtr = True
    link.rts = True
    link.port = args.port
    link.open()
    link.rts = False
    link.dtr = False

    def listen(seconds):
        end = time.monotonic() + seconds
        while time.monotonic() < end:
            data = link.read(4096)
            if data:
                sys.stdout.write(data.decode('utf-8', 'replace'))
                sys.stdout.flush()

    try:
        listen(0.3)
        for command in args.commands:
            print(f'>>> {command}', flush=True)
            link.write(command.encode() + b'\n')
            listen(args.gap)
        listen(args.listen)
    finally:
        link.close()


if __name__ == '__main__':
    main()
