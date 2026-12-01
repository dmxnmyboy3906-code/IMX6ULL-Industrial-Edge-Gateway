#!/usr/bin/env python3
"""只读 Web 页面。通过 MySQL 查询数据，不直接占用串口或 MQTT。"""
import argparse
from datetime import datetime, timezone, timedelta
from flask import Flask, jsonify, render_template, request, Response
from common import load_config, mysql_connect

app = Flask(__name__)
CFG = None
BJ = timezone(timedelta(hours=8))


def iso_display(dt):
    """将 MySQL 存的 UTC DATETIME 显示为北京时间，不修改原始记录。"""
    if dt is None:
        return None
    return dt.replace(tzinfo=timezone.utc).astimezone(BJ).strftime("%Y-%m-%d %H:%M:%S")


def select_rows(sql, args=()):
    conn = mysql_connect(CFG)
    cur = conn.cursor(dictionary=True)
    try:
        cur.execute(sql, args)
        return cur.fetchall()
    finally:
        cur.close()
        conn.close()


@app.get("/")
def homepage():
    return render_template("index.html")


@app.get("/api/readings")
def readings():
    device = request.args.get("device", "imx6ull_01")[:64]
    try:
        limit = min(1000, max(1, int(request.args.get("limit", "180"))))
    except ValueError:
        return jsonify({"error": "limit 必须是整数"}), 400
    rows = select_rows(
        "SELECT device_id,seq,sampled_at_utc,server_received_utc,temperature,humidity "
        "FROM readings WHERE device_id=%s ORDER BY seq DESC LIMIT %s",
        (device, limit),
    )
    # 返回时间升序，方便画趋势曲线。
    rows.reverse()
    for row in rows:
        row["sample_time"] = iso_display(row.pop("sampled_at_utc"))
        row["receive_time"] = iso_display(row.pop("server_received_utc"))
        row["temperature"] = float(row["temperature"])
        row["humidity"] = float(row["humidity"])
    resp = jsonify(rows)
    resp.headers["Cache-Control"] = "no-store"
    return resp


@app.get("/api/stats")
def stats():
    device = request.args.get("device", "imx6ull_01")[:64]
    total = select_rows("SELECT COUNT(*) AS n FROM readings WHERE device_id=%s", (device,))[0]["n"]
    latest = select_rows(
        "SELECT seq,temperature,humidity,server_received_utc FROM readings "
        "WHERE device_id=%s ORDER BY seq DESC LIMIT 1", (device,)
    )
    latest = latest[0] if latest else None
    info = {"device_id": device, "total": total, "latest": None, "online": False}
    if latest:
        received = latest["server_received_utc"]
        # 这里只是根据最近入库时间推断在线；不是设备心跳。
        info["online"] = abs((datetime.now(timezone.utc).replace(tzinfo=None) - received).total_seconds()) <= 15
        info["latest"] = {
            "seq": latest["seq"],
            "temperature": float(latest["temperature"]),
            "humidity": float(latest["humidity"]),
            "receive_time": iso_display(received),
        }
    resp = jsonify(info)
    resp.headers["Cache-Control"] = "no-store"
    return resp


@app.get("/api/devices")
def devices():
    rows = select_rows("SELECT device_id,COUNT(*) AS total FROM readings GROUP BY device_id ORDER BY device_id")
    return jsonify(rows)


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("--lan", action="store_true", help="局域网访问；默认仅 Ubuntu 本机可访问")
    args = parser.parse_args()
    CFG = load_config()
    print("浏览器访问: http://127.0.0.1:5000 （局域网模式可访问 Ubuntu IP:5000）")
    app.run(host="0.0.0.0" if args.lan else "127.0.0.1", port=5000, debug=False)
