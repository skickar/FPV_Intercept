"""Identity guard and native-image analysis checks; no hardware or network."""
import binascii
from pathlib import Path
import sys
import tempfile
import unittest

sys.path.insert(0,str(Path(__file__).resolve().parents[1]/'tools'))
from regression_capture import resolve
from regression_frame_stats import summarize


class RegressionTools(unittest.TestCase):
    def test_identity_guard(self):
        devices=[{'usb_id':'OLD'},{'usb_id':'NEW'}]
        self.assertEqual(resolve(devices,{'control':'old','candidate':'new'})['candidate']['usb_id'],'NEW')
        self.assertEqual(len(resolve(devices,{'candidate':'NEW'})),1)
        with self.assertRaises(ValueError):resolve(devices,{'control':'MISSING','candidate':'NEW'})
        with self.assertRaises(ValueError):resolve(devices,{'control':'OLD','candidate':'OLD'})
        with self.assertRaises(ValueError):resolve(devices+[{'usb_id':'NEW'}],{'candidate':'NEW'})

    def test_native_frame_histogram_and_crc(self):
        with tempfile.TemporaryDirectory() as tmp:
            p=Path(tmp)/'frame.pgm';pixels=bytes([0,255])*(128*240//2)
            crc=binascii.crc32(pixels)&0xffffffff
            header=f'P5\n# mhz=5880 norm=2 synthetic=1 crc32={crc:08x}\n128 240\n255\n'.encode()
            p.write_bytes(header+pixels);s=summarize(p)
            self.assertEqual(s['mean'],127.5);self.assertEqual(s['median'],127.5)
            self.assertEqual(s['p01'],0);self.assertEqual(s['p99'],255)
            self.assertEqual(s['black_fraction'],.5);self.assertEqual(s['white_fraction'],.5)
            self.assertEqual(s['mhz'],5880);self.assertEqual(s['synthetic'],1)
            p.write_bytes(header+b'\x01'+pixels[1:])
            with self.assertRaisesRegex(ValueError,'CRC'):summarize(p)
            p.write_bytes(header+pixels[:-1])
            with self.assertRaisesRegex(ValueError,'length'):summarize(p)


if __name__=='__main__':unittest.main()
