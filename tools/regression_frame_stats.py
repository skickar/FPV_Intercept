#!/usr/bin/env python3
"""Summarize native FPV PGM luminance; only matched scenes support comparisons.

Endpoint pixel counts describe rendered image levels, not ADC clipping.
No RF or device operations, no image writes and no external dependencies.
"""
import argparse
import binascii
import json
import math
from pathlib import Path
import re


def summarize(path):
    raw=Path(path).read_bytes()
    dims=re.search(rb'\n128 (240|288)\n255\n',raw)
    if not raw.startswith(b'P5\n') or not dims:raise ValueError('Expected native 128x240/288 FPV PGM')
    pixels=raw[dims.end():];height=int(dims[1])
    if len(pixels)!=128*height:raise ValueError('Incorrect PGM pixel length')
    crc=binascii.crc32(pixels)&0xffffffff
    expected=re.search(rb'crc32=([0-9a-fA-F]{8})',raw[:dims.start()])
    if expected and crc!=int(expected[1],16):raise ValueError('Pixel CRC mismatch')
    hist=[0]*256
    for v in pixels:hist[v]+=1
    def order(rank):
        count=0
        for value,n in enumerate(hist):
            count+=n
            if count>rank:return value
        raise AssertionError('Histogram rank')
    def quantile(q):
        rank=(len(pixels)-1)*q;lo=math.floor(rank);hi=math.ceil(rank)
        return order(lo)+(order(hi)-order(lo))*(rank-lo)
    result={'file':str(path),'width':128,'height':height,'crc32':f'{crc:08x}',
            'mean':sum(i*n for i,n in enumerate(hist))/len(pixels),
            'p01':quantile(.01),'p05':quantile(.05),'median':quantile(.5),
            'p95':quantile(.95),'p99':quantile(.99),
            'black_fraction':hist[0]/len(pixels),'white_fraction':hist[255]/len(pixels),
            'note':'Compare only matched scene/lighting/gain/frequency and native export paths; endpoint fractions are not ADC clipping.'}
    for key in ('mhz','norm','synthetic','t_us'):
        m=re.search(rb'\b'+key.encode()+rb'=(\d+)',raw[:dims.start()])
        result[key]=int(m[1]) if m else None
    return result


if __name__=='__main__':
    p=argparse.ArgumentParser(description=__doc__);p.add_argument('files',type=Path,nargs='+');a=p.parse_args()
    print(json.dumps([summarize(f) for f in a.files],indent=2))
