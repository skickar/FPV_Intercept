#!/usr/bin/env python3
"""Run on workbench: export only the recorder's last completed PGM.

Run REC OFF, wait for queued=0/busy=0, then CONSOLE before invoking this tool.
Uses the existing serial fan-out and portal, without opening USB or resetting.
"""
import argparse
import binascii
import json
from pathlib import Path
import re
import socket
import time
import urllib.request

p=argparse.ArgumentParser()
p.add_argument('--output',required=True)
p.add_argument('--slot',default='AUTO-5')
a=p.parse_args()
portal='http://127.0.0.1:8080'
def request(path,body=None):
    data=None if body is None else json.dumps(body).encode()
    req=urllib.request.Request(portal+path,data=data,
                               headers={'Content-Type':'application/json'})
    with urllib.request.urlopen(req,timeout=15) as r:
        return json.load(r)
slot=next(s for s in request('/api/devices')['slots'] if s['label']==a.slot)
if not slot['present'] or not slot['running']:
    raise SystemExit('Board unavailable')
with socket.create_connection(('127.0.0.1',slot['monitor_port']),timeout=5) as s:
    s.settimeout(.2)
    result=request('/api/serial/write',{'slot':a.slot,'text':'SDGET','newline':True})
    if not result.get('ok'):
        raise SystemExit('SDGET write failed')
    buffer=b'';deadline=time.monotonic()+12
    while time.monotonic()<deadline:
        try:
            chunk=s.recv(16384)
        except socket.timeout:
            continue
        if not chunk:break
        buffer+=chunk
        match=re.search(rb'(?:^|\n)SDDATA (\d+) ([^\r\n]+)\r?\n',buffer)
        if match:
            size=int(match[1])
            if size>45000:raise SystemExit('Export size exceeds snapshot limit')
            if len(buffer)>=match.end()+size+7:
                payload=buffer[match.end():match.end()+size]
                if not buffer[match.end()+size:].startswith(b'\nSDEND\n'):
                    raise SystemExit('Export did not complete')
                break
        if (b'SD ERROR' in buffer or b'FPV ERROR' in buffer) and not match:
            raise SystemExit(buffer.decode(errors='replace'))
        if len(buffer)>100000:raise SystemExit('Unexpected serial data')
    else:
        raise SystemExit('Timed out waiting for SD export')
    if not match or len(buffer)<match.end()+size+7:
        raise SystemExit('Incomplete SD export')
    dimensions=re.search(rb'\n128 (240|288)\n255\n',payload)
    crc_field=re.search(rb'crc32=([0-9a-f]{8})',payload[:4096])
    if not payload.startswith(b'P5\n# FPV_Intercept v1') or not dimensions or not crc_field:
        raise SystemExit('Invalid PGM header')
    height=int(dimensions[1]);pixels=payload[dimensions.end():]
    crc=binascii.crc32(pixels)&0xffffffff
    if len(pixels)!=128*height or crc!=int(crc_field[1],16):
        raise SystemExit('PGM pixel length/CRC mismatch')
    ages=re.search(rb'\n# age_ms ([^\n]+)',payload[:dimensions.start()])
    flags=re.search(rb'\n# flags_hex ([0-9a-f]+)',payload[:dimensions.start()])
    if not ages or len(ages[1].split())!=height or not flags or len(flags[1])!=2*height:
        raise SystemExit('PGM row metadata mismatch')
    path=Path(a.output)
    with path.open('xb') as f:f.write(payload)
    print(json.dumps({'file':str(path),'source':match[2].decode(),
                      'bytes':len(payload),'width':128,'height':height,
                      'crc32':f'{crc:08x}','verified':True}))
