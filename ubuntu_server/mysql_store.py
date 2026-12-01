"""MySQL 持久化模块：写入并提交成功以后，才允许发送应用层 ACK。"""
import math
from common import utc_now_naive, validate_sample


def persist(conn, device_id, seq, temp, hum, sampled_at, received_at=None):
    """保存一条记录，返回 True=首次写入，False=重复重试。

    两层保障：
    1) 数据库主键 (device_id,seq) 阻止重复插入；
    2) 先 SELECT 检查已有数据，避免相同序号对应不同温湿度。
    """
    cur = conn.cursor()
    try:
        cur.execute(
            "SELECT temperature, humidity, sampled_at_utc FROM readings "
            "WHERE device_id=%s AND seq=%s FOR UPDATE",
            (device_id, seq),
        )
        old = cur.fetchone()
        if old is not None:
            if not (math.isclose(float(old[0]), temp, abs_tol=0.05) and
                    math.isclose(float(old[1]), hum, abs_tol=0.05)):
                raise ValueError(f"同一设备和序号的数据内容冲突: {device_id}/{seq}")
            # 数据库早期记录若无采样时间，保持空值；不凭猜测补写。
            conn.commit()
            return False
        cur.execute(
            "INSERT INTO readings "
            "(device_id,seq,sampled_at_utc,server_received_utc,temperature,humidity) "
            "VALUES (%s,%s,%s,%s,%s,%s)",
            (device_id, seq, sampled_at, received_at or utc_now_naive(), temp, hum),
        )
        conn.commit()  # 只有提交成功，调用方才会发布 ACK
        return True
    except Exception:
        conn.rollback()
        raise
    finally:
        cur.close()


def store_payload(conn, payload):
    """兼容开发板 V3.2 现有 JSON 协议。"""
    device_id, seq, temp, hum, sampled = validate_sample(payload)
    new = persist(conn, device_id, seq, temp, hum, sampled)
    return device_id, seq, new
