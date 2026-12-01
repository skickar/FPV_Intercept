#!/usr/bin/env python3
"""Send newline-terminated commands to the board's USB console and print replies.

    board_talk.py PORT [--listen SECONDS] [--gap SECONDS] [COMMAND ...]

Opens the port without asserting DTR/RTS where the platform allows, never
flushes (a firmware that is not reading must not hang the host) and never
resets the board. Works with the receiver and with tests/bringup.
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
    link = serial.Serial()
    link.port = args.port
    link.baudrate = 115200
    link.timeout = 0.05
    link.write_timeout = 1.0
    link.dtr = False
    link.rts = False
    link.open()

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
