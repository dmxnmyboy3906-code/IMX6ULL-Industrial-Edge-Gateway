"""开发板上传 JSON 的协议解析与服务器配置，方便其他文件复用。"""
import configparser
from datetime import datetime, timezone
import json
import math
from pathlib import Path

ROOT = Path(__file__).resolve().parent


def load_config():
    """读取本地配置：密码保存在 chmod 600 的 config.ini 中。"""
    path = ROOT / "config.ini"
    if not path.exists():
        raise RuntimeError("请先将 config.ini.example 复制为 config.ini，填写密码")
    cfg = configparser.ConfigParser()
    cfg.read(path, encoding="utf-8")
    for section in ("mysql", "mqtt"):
        if section not in cfg:
            raise RuntimeError(f"缺少配置段 [{section}]")
        if cfg[section].get("password", "CHANGE_ME") == "CHANGE_ME":
            raise RuntimeError(f"请在 config.ini 中填写 [{section}] 的真实密码")
    return cfg


def mysql_connect(cfg):
    """MySQL 只监听 Ubuntu 本机，开发板不直接访问数据库端口。"""
    import mysql.connector
    return mysql.connector.connect(
        host=cfg["mysql"].get("host", "127.0.0.1"),
        port=cfg["mysql"].getint("port", 3306),
        user=cfg["mysql"]["user"],
        password=cfg["mysql"]["password"],
        database=cfg["mysql"]["database"],
        connection_timeout=5,
        autocommit=False,
    )


def utc_now_naive():
    """MySQL DATETIME 用 UTC，但不附加时区；Web 显示时再转北京时间。"""
    return datetime.now(timezone.utc).replace(tzinfo=None)


def iso_utc_to_mysql(value):
    """解析开发板给出的 UTC 字符串，数据库保存 DATETIME。"""
    if value is None:
        return None  # 兼容旧版 V3：旧消息没有采样时刻
    if not isinstance(value, str):
        raise ValueError("ts_utc 必须是 UTC 时间字符串")
    return datetime.strptime(value, "%Y-%m-%dT%H:%M:%SZ")


def validate_sample(payload):
    """检查真实 MQTT 消息字段，拒绝坏数据，不向开发板回 ACK。"""
    obj = json.loads(payload)
    if not isinstance(obj, dict):
        raise ValueError("消息必须是 JSON 对象")
    device_id, seq = obj.get("device_id"), obj.get("seq")
    if not isinstance(device_id, str) or not (1 <= len(device_id) <= 64):
        raise ValueError("设备编号无效")
    if type(seq) is not int or seq <= 0:
        raise ValueError("seq 必须是正整数")
    temperature = float(obj["temperature"])
    humidity = float(obj["humidity"])
    if not math.isfinite(temperature) or not math.isfinite(humidity):
        raise ValueError("温湿度必须是有效数字")
    if not -100 <= temperature <= 200 or not 0 <= humidity <= 100:
        raise ValueError("温湿度超出合理测试范围")
    sampled = iso_utc_to_mysql(obj.get("ts_utc"))
    return device_id, seq, round(temperature, 1), round(humidity, 1), sampled


