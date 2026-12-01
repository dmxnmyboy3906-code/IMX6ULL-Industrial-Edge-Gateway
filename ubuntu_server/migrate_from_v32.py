#!/usr/bin/env python3
"""一次性导入旧 Ubuntu SQLite 的历史数据，避免升级 MySQL 后历史记录消失。

本脚本只读取旧 server.db；如果已经导入过，主键和 persist 会去重。
运行前先停止旧 server.py，并建议临时停止板端采集，避免切换时出现空窗。
"""
import argparse
from pathlib import Path
import sqlite3
from common import load_config, mysql_connect, iso_utc_to_mysql
from mysql_store import persist

ROOT = Path(__file__).resolve().parent
DEFAULT_OLD = ROOT.parent / "imx6ull_v32_ubuntu_server" / "data" / "server.db"


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--old-db", type=Path, default=DEFAULT_OLD)
    args = parser.parse_args()
    old_db = args.old_db.expanduser().resolve()
    if not old_db.is_file():
        raise SystemExit(f"未找到旧服务器数据库: {old_db}")
    old = sqlite3.connect(f"file:{old_db}?mode=ro", uri=True)
    mysql = mysql_connect(load_config())
    inserted, skipped = 0, 0
    try:
        rows = old.execute(
            "SELECT device_id, seq, sampled_at_utc, server_received_utc, "
            "temperature, humidity FROM readings ORDER BY device_id, seq"
        )
        for device, seq, sample_time, receive_time, temp, hum in rows:
            # 旧版没有 sampled_at_utc 的数据保持 NULL，不伪造采样时间。
            sampled = iso_utc_to_mysql(sample_time)
            received = iso_utc_to_mysql(receive_time)
            if persist(mysql, device, seq, round(float(temp), 1),
                       round(float(hum), 1), sampled, received):
                inserted += 1
            else:
                skipped += 1
        print(f"[迁移完成] 新写入 {inserted} 条，已存在 {skipped} 条")
    finally:
        mysql.close()
        old.close()


if __name__ == "__main__":
    main()
