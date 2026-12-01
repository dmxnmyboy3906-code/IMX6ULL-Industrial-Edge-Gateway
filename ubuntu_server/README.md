# Ubuntu MySQL + Web 服务

这一部分运行在 Ubuntu 虚拟机中，不运行在 I.MX6ULL 板上。

- `mqtt_ingest.py`：接收 `factory/gateway01/telemetry`，写入 MySQL，提交成功后发布 `factory/gateway01/ack`。
- `mysql_store.py`：执行插入、事务提交和 `(device_id, seq)` 去重。
- `web_app.py`：只读 Flask API `/api/readings`、`/api/stats`、`/api/devices`。
- `templates/` + `static/`：浏览器监控页，3 秒轮询最新数据。
- `schema.sql`：创建数据库 `edge_gateway` 及表 `readings`。
- `migrate_from_v32.py`：可选地将旧版 Ubuntu SQLite `server.db` 导入 MySQL；**不是**采集或 Web 正常运行的必要步骤。

## 首次运行

在 Ubuntu 的 `ubuntu_server/` 目录中：

```bash
sudo systemctl start mysql mosquitto
sudo mysql < schema.sql
python3 -m venv .venv
source .venv/bin/activate
python -m pip install -r requirements.txt
cp config.ini.example config.ini
chmod 600 config.ini
```

请先在 MySQL 创建只读/写入所需权限的 `edgeapp` 用户，并在 Mosquitto 配置可连接的账号与监听端口。两者**不会因为安装本项目自动创建**。详细 SQL 和网络说明见 [部署教程](../docs/DEPLOY_CN.md)。

编辑 `config.ini` 填自己的 MySQL 和 MQTT 密码；不要提交该文件。检查连接：

```bash
python -c 'from common import load_config,mysql_connect; c=mysql_connect(load_config()); print("MySQL OK"); c.close()'
python -m unittest discover -s tests -v
```

## 两个独立的 Ubuntu 终端

```bash
# 终端 A，先 cd 到 ubuntu_server、source .venv/bin/activate
python mqtt_ingest.py
```

```bash
# 终端 B，先 cd 到 ubuntu_server、source .venv/bin/activate
python web_app.py --lan
```

在能够访问 Ubuntu 的 Windows 浏览器打开 `http://192.168.10.30:5000`（地址是示例）。**切记不要和旧 V3.2 的 `server.py` 同时运行**，因为两套程序的 ACK 含义不同。

## 查看已经入库的温湿度

```bash
sudo mysql -e "SELECT COUNT(*) FROM edge_gateway.readings;"
sudo mysql -e "SELECT seq,DATE_ADD(sampled_at_utc, INTERVAL 8 HOUR) AS beijing_time,temperature,humidity FROM edge_gateway.readings ORDER BY seq DESC LIMIT 10;"
```

这里 MySQL 保存 UTC 时间，页面展示为北京时间。Web 只读、无用户登录；Flask 开发服务器与明文 MQTT 仅适合本地可信网络演示。
