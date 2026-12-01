#!/usr/bin/env python3
"""主机集成测试：伪装 MQTT Broker，验证板端发消息、收 stored ACK、更新 uploaded。
无需连接外网/开发板；先用主机 gcc 编译 edge_gateway_v32。"""
import json
import os
from pathlib import Path
import signal
import socket
import sqlite3
import subprocess
import tempfile
import threading
import time

ROOT = Path(__file__).resolve().parents[1]


def exact(sock, n):
    data = b""
    while len(data) < n:
        piece = sock.recv(n - len(data))
        if not piece:
            raise EOFError("socket closed")
        data += piece
    return data


def read_packet(sock):
    header = exact(sock, 1)[0]
    remaining, multiplier = 0, 1
    for _ in range(4):
        b = exact(sock, 1)[0]
        remaining += (b & 127) * multiplier
        if not (b & 128):
            break
        multiplier *= 128
    return header, exact(sock, remaining)


def encode_len(n):
    out = bytearray()
    while True:
        v = n % 128
        n //= 128
        out.append(v | (0x80 if n else 0))
        if not n:
            return bytes(out)


def string(t):
    raw = t.encode('utf8')
    return len(raw).to_bytes(2, 'big') + raw


class FakeBroker:
    def __init__(self):
        self.sock = socket.socket()
        self.sock.bind(("127.0.0.1", 0))
        self.sock.listen(1)
        self.port = self.sock.getsockname()[1]
        self.received = {}
        self.pubacks = []
        self.errors = []

    def serve(self):
        try:
            with self.sock:
                conn, _ = self.sock.accept()
                with conn:
                    conn.settimeout(10)
                    h, _ = read_packet(conn)
                    assert h == 0x10
                    conn.sendall(bytes([0x20, 0x02, 0x00, 0x00]))
                    h, data = read_packet(conn)
                    assert h == 0x82
                    packet_id = data[:2]
                    conn.sendall(b'\x90\x03' + packet_id + b'\x01')
                    while True:
                        h, b = read_packet(conn)
                        kind = h >> 4
                        if kind == 3:
                            tl = int.from_bytes(b[:2], 'big')
                            topic = b[2:2+tl].decode()
                            assert topic == 'factory/gateway01/telemetry'
                            sample = json.loads(b[2+tl:])
                            seq = sample['seq']
                            assert sample.get('ts_utc', '').endswith('Z')
                            self.received[seq] = sample
                            ack = json.dumps({'device_id': sample['device_id'],
                                              'seq': seq, 'status': 'stored'})
                            pay = string('factory/gateway01/ack') + b'\x00\x23' + ack.encode()
                            conn.sendall(b'\x32' + encode_len(len(pay)) + pay)
                        elif kind == 4:
                            self.pubacks.append(int.from_bytes(b, 'big'))
                        elif kind == 12:
                            conn.sendall(b'\xd0\x00')
        except (EOFError, socket.timeout, ConnectionResetError, BrokenPipeError):
            pass
        except BaseException as exc:
            self.errors.append(repr(exc))


def main():
    b = FakeBroker()
    thread = threading.Thread(target=b.serve, daemon=True)
    thread.start()
    with tempfile.TemporaryDirectory() as d:
        dbpath = Path(d) / 'gateway.db'
        conn = sqlite3.connect(dbpath)
        conn.execute('''CREATE TABLE sensor_data (
            id INTEGER PRIMARY KEY AUTOINCREMENT,
            device_id TEXT NOT NULL, ts_epoch INTEGER NOT NULL,
            ts_utc TEXT NOT NULL, temperature REAL NOT NULL,
            humidity REAL NOT NULL,
            uploaded INTEGER NOT NULL DEFAULT 0 CHECK(uploaded IN (0, 1)))''')
        for i in range(1, 4):
            conn.execute('INSERT INTO sensor_data(device_id,ts_epoch,ts_utc,temperature,humidity) VALUES(?,?,?,?,?)',
                         ('imx6ull_01', 1795000000 + i, f'2026-11-19T09:00:0{i}Z', 21.0 + i, 45.0))
        conn.commit()
        conn.close()
        cfg = Path(d) / 'gateway.conf'
        cfg.write_text(f'''broker_ip=127.0.0.1
broker_port={b.port}
mqtt_user=gateway
mqtt_password=fake-password
client_id=imx6ull_01
topic=factory/gateway01/telemetry
serial_device=/dev/null
interval_sec=2
db_path={dbpath}
''')
        with subprocess.Popen([str(ROOT / 'edge_gateway_v32'), str(cfg), '--demo'],
                              stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
                              text=True) as proc:
            time.sleep(7)
            proc.send_signal(signal.SIGINT)
            output, _ = proc.communicate(timeout=5)
        print(output)
        con = sqlite3.connect(dbpath)
        uploaded = con.execute('SELECT COUNT(*) FROM sensor_data WHERE uploaded=1').fetchone()[0]
        unuploaded = con.execute('SELECT COUNT(*) FROM sensor_data WHERE uploaded=0').fetchone()[0]
        old_ids = con.execute('SELECT id FROM sensor_data WHERE id<=3 AND uploaded=1').fetchall()
        con.close()
        print('mock received ids', sorted(b.received))
        print('PUBACKs', b.pubacks, 'uploaded', uploaded, 'unuploaded', unuploaded)
        assert not b.errors, b.errors
        assert len(old_ids) == 3, '断网积压的3条旧记录没有全部确认'
        assert uploaded >= 4, '需要确认至少一条新采集记录'
        assert len(b.pubacks) >= 3, '没有正确回复 Broker 的 QoS1 PUBACK'
    print('PASS: V3.2 C端补传、ACK、SQLite状态更新成功')


if __name__ == '__main__':
    main()
