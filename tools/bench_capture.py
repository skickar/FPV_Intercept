#!/usr/bin/env python3
"""Run on the workbench: capture fresh serial fan-out, optionally send commands.

Does not open the USB device or assert DTR/RTS. Output is JSON Lines, including
parsed FPV status records. No radio transmitter is controlled by this tool.
"""
import argparse
import json
import socket
import queue
import threading
import time
import urllib.request

p = argparse.ArgumentParser()
p.add_argument('--portal', default='http://127.0.0.1:8080')
p.add_argument('--slot', default='AUTO-5')
p.add_argument('--seconds', type=float, default=8)
p.add_argument('--command', action='append', default=[])
p.add_argument('--at', action='append', default=[], metavar='SECONDS:COMMAND',
               help='Send a timed command while capturing (portal write runs in a worker).')
a = p.parse_args()
if not 0 < a.seconds <= 60:
    p.error('--seconds must be in (0, 60]')
scheduled=[]
for item in a.at:
    try:
        when,command=item.split(':',1)
        when=float(when)
        if not 0 <= when < a.seconds or not command.strip():
            raise ValueError()
        scheduled.append((when,command))
    except ValueError:
        p.error('--at needs SECONDS:COMMAND within the capture duration')
scheduled.sort()
def request(path, body=None):
    req = urllib.request.Request(a.portal + path)
    if body is not None:
        req.data = json.dumps(body).encode()
        req.add_header('Content-Type', 'application/json')
    with urllib.request.urlopen(req, timeout=15) as r:
        return json.load(r)
def emit(x):
    print(json.dumps(x), flush=True)
slot = next(s for s in request('/api/devices')['slots'] if s['label'] == a.slot)
if not slot['present'] or not slot['running']:
    raise SystemExit('Selected slot is not present/running')
with socket.create_connection(('127.0.0.1', slot['monitor_port']), timeout=5) as monitor:
    monitor.settimeout(.2)
    for command in a.command:
        result=request('/api/serial/write', {'slot':a.slot,'text':command,'newline':True})
        emit({'event':'command','command':command,'result':result})
        if not result.get('ok'):
            raise SystemExit('Command write failed')
        time.sleep(.3)
    started=time.monotonic()
    end=started+a.seconds
    replies=queue.Queue()
    def timed_write(command):
        try:
            result=request('/api/serial/write', {'slot':a.slot,'text':command,'newline':True})
            replies.put({'event':'timed_command_result','command':command,'result':result})
        except Exception as error:
            replies.put({'event':'timed_command_result','command':command,'error':str(error)})
    buffer=b''
    while time.monotonic()<end:
        while scheduled and time.monotonic()-started>=scheduled[0][0]:
            when,command=scheduled.pop(0)
            emit({'event':'timed_command_dispatch','command':command,
                  'monotonic':time.monotonic(),'elapsed':time.monotonic()-started})
            threading.Thread(target=timed_write,args=(command,),daemon=True).start()
        while not replies.empty():
            emit(replies.get())
        try:
            chunk=monitor.recv(16384)
        except socket.timeout:
            continue
        if not chunk:
            break
        buffer+=chunk
        while b'\n' in buffer:
            raw,buffer=buffer.split(b'\n',1)
            line=raw.decode('utf8',errors='replace').rstrip('\r')
            record={'event':'serial','monotonic':time.monotonic(),'text':line}
            if line.startswith('FPV mhz='):
                record['status']={key:int(value) for key,value in
                    (item.split('=',1) for item in line.split()[1:] if '=' in item)}
            emit(record)
    while not replies.empty():
        emit(replies.get())
emit({'event':'capture_finished','seconds':a.seconds})
