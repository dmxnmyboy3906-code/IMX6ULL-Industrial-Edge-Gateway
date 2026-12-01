import json
import unittest
from common import validate_sample, iso_utc_to_mysql

class ProtocolTest(unittest.TestCase):
    def test_v32(self):
        msg = json.dumps({"device_id":"imx6ull_01", "seq":455,
                          "temperature":24.8999996, "humidity":44.7,
                          "ts_utc":"2026-11-24T06:21:05Z"})
        dev, seq, temp, hum, sample = validate_sample(msg)
        self.assertEqual((dev,seq,temp,hum),("imx6ull_01",455,24.9,44.7))
        self.assertEqual(sample.year,2026)

    def test_old_v3_without_ts(self):
        msg = '{"device_id":"imx6ull_01","seq":100,"temperature":22.5,"humidity":50.2}'
        self.assertIsNone(validate_sample(msg)[4])

    def test_bad_data(self):
        with self.assertRaises(ValueError):
            validate_sample('{"device_id":"imx6ull_01","seq":0,"temperature":25,"humidity":33}')

if __name__=='__main__': unittest.main()
