"""Regenerate the channel list from the supplied Betaflight VTX table."""
import json
from pathlib import Path

root = Path(__file__).resolve().parents[1]
table = json.loads((root / "babyape-vtx.json").read_text())
channels = []
for band in table["vtx_table"]["bands_list"]:
    for index, mhz in enumerate(band["frequencies"], 1):
        if mhz:
            if not 4792 <= mhz <= 5990:
                raise ValueError(f"Channel outside supported receiver range: {mhz}")
            channels.append((f"{band['letter']}{index}", mhz))
text = ('/* Generated from babyape-vtx.json; zeros are unavailable channels. */\n'
        '#pragma once\n'
        'static const struct { const char *name; unsigned mhz; } fpv_channels[] = {\n')
text += ''.join('    {"%s", %d},\n' % pair for pair in channels)
text += ('};\n'
         '#define FPV_CHANNEL_COUNT (sizeof(fpv_channels)/sizeof(fpv_channels[0]))\n')
(root / 'main/fpv_channels.h').write_text(text)
print(f'{len(channels)} channel entries, {len(set(mhz for _, mhz in channels))} frequencies')
