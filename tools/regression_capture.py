#!/usr/bin/env python3
"""Run on workbench6: read-only, simultaneous receiver telemetry by USB identity.

Does not flash, reset, send radio/serial commands or control a transmitter.
Both boards are required unless --candidate-only is explicitly selected.
"""
import argparse
import json
from pathlib import Path
import selectors
import socket
import subprocess
import time
import urllib.request


def identify(portal):
    with urllib.request.urlopen(portal+'/api/devices',timeout=10) as r:
        slots=json.load(r)['slots']
    found=[]
    for slot in slots:
        if not slot.get('present') or not slot.get('running') or not slot.get('devnode'):
            continue
        result=subprocess.run(['udevadm','info','-q','property','-n',slot['devnode']],
                              check=True,capture_output=True,text=True)
        props=dict(line.split('=',1) for line in result.stdout.splitlines() if '=' in line)
        serial=props.get('ID_SERIAL_SHORT','').upper()
        if not serial:
            serial=props.get('ID_SERIAL','').rsplit('_',1)[-1].upper()
        found.append({'usb_id':serial,'slot':slot['label'],'devnode':slot['devnode'],
                      'monitor_port':slot['monitor_port'],'physical_path':slot['slot_key'],
                      'device_event_sequence':slot.get('seq')})
    return found


def resolve(found,expected):
    selected={}
    for role,usb in expected.items():
        matches=[d for d in found if d['usb_id']==usb.upper()]
        if len(matches)!=1:
            raise ValueError(f'{role}: expected one {usb}, found {len(matches)}; do not substitute another slot')
        selected[role]=matches[0]
    if len({x['usb_id'] for x in selected.values()})!=len(selected):
        raise ValueError('Control and candidate must be different devices')
    return selected


def main():
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument('action',choices=['identify','capture'])
    p.add_argument('--portal',default='http://127.0.0.1:8080')
    p.add_argument('--control-id',default='10:BD:A3:DD:8F:64')
    p.add_argument('--candidate-id',default='10:BD:A3:DD:8F:B0')
    p.add_argument('--candidate-only',action='store_true')
    p.add_argument('--seconds',type=float,default=8)
    p.add_argument('--output',type=Path)
    a=p.parse_args()
    if not 0<a.seconds<=10:p.error('--seconds must be in (0,10]')
    found=identify(a.portal)
    if a.action=='identify':
        print(json.dumps({'present_devices':found},indent=2));return
    if not a.output:p.error('capture requires --output (a new directory)')
    expected={'candidate':a.candidate_id}
    if not a.candidate_only:expected['control']=a.control_id
    try:selected=resolve(found,expected)
    except ValueError as e:p.error(str(e))
    a.output.mkdir(parents=True,exist_ok=False)
    meta={'boards':selected,'seconds':a.seconds,'candidate_only':a.candidate_only,
          'started_utc':time.strftime('%Y-%m-%dT%H:%M:%SZ',time.gmtime()),
          'note':'First status interval may begin before capture. No configuration or image-quality equivalence is inferred.'}
    (a.output/'run.json').write_text(json.dumps(meta,indent=2)+'\n')
    selector=selectors.DefaultSelector();streams={}
    try:
        for role,d in selected.items():
            s=socket.create_connection(('127.0.0.1',d['monitor_port']),timeout=5)
            s.setblocking(False);selector.register(s,selectors.EVENT_READ,role)
            streams[role]={'socket':s,'buffer':b'','file':(a.output/(role+'.jsonl')).open('x'),
                           'status_count':0,'closed':False}
        print(json.dumps({'event':'capture_started',**meta}),flush=True)
        end=time.monotonic()+a.seconds
        while time.monotonic()<end:
            for key,_ in selector.select(timeout=min(.2,max(0,end-time.monotonic()))):
                role=key.data;state=streams[role]
                try:chunk=key.fileobj.recv(16384)
                except BlockingIOError:continue
                if not chunk:
                    state['closed']=True;selector.unregister(key.fileobj);continue
                state['buffer']+=chunk
                while b'\n' in state['buffer']:
                    raw,state['buffer']=state['buffer'].split(b'\n',1)
                    line=raw.decode(errors='replace').rstrip('\r')
                    record={'monotonic':time.monotonic(),'board':role,'text':line}
                    if line.startswith('FPV mhz='):
                        try:record['status']={k:int(v) for k,v in (x.split('=',1) for x in line.split()[1:])}
                        except ValueError:record['parse_error']=True
                        record['first_status_interval']=state['status_count']==0
                        state['status_count']+=1
                    state['file'].write(json.dumps(record)+'\n');state['file'].flush()
                if len(state['buffer'])>65536:raise RuntimeError(f'{role}: unexpected unframed serial data')
        print(json.dumps({'event':'capture_window_finished','switch_video_off_now':True}),flush=True)
        identity_error=None
        try:
            final=resolve(identify(a.portal),expected)
            for role,d in selected.items():
                if any(d[k]!=final[role][k] for k in ('physical_path','monitor_port','device_event_sequence')):
                    identity_error=f'{role}: device changed/reconnected during the capture'
        except ValueError as e:identity_error=str(e)
        result={role:{'status_count':s['status_count'],'disconnected':s['closed']} for role,s in streams.items()}
        result['identity_error']=identity_error
        (a.output/'summary.json').write_text(json.dumps(result,indent=2)+'\n')
        print(json.dumps({'event':'capture_finished','boards':result}),flush=True)
        if identity_error or any(not s['status_count'] or s['closed'] for s in streams.values()):
            raise SystemExit('Incomplete receiver capture; do not treat as a valid A/B comparison')
    finally:
        selector.close()
        for s in streams.values():s['socket'].close();s['file'].close()


if __name__=='__main__':main()
