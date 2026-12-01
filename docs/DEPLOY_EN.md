# Deployment guide (V4.2)

This guide covers a first-time source deployment. If your board and server already work, you do not need to reinstall MySQL or rebuild unchanged components.

## 1. Board and network

- I.MX6ULL eMMC board, RS485 Modbus temperature/humidity sensor and 7-inch LCD. The OV5640 camera is optional for acquisition and web operation.
- Example addresses: board `192.168.10.20/24`, Ubuntu `192.168.10.30/24`. Change these to match your setup.
- Expected serial device `/dev/ttymxc2`; expected camera `/dev/video1`. Confirm against the actual board image.
- The sensor code assumes Modbus slave 1 at 9600 8N1, reading holding registers 0 and 1. Adapt `board_gateway/src/sensor_modbus.c` for other sensors.
- Check that the board and Ubuntu can reach each other, and set **correct system time** on both.

For a temporary board IP:

```bash
ifconfig eth0 192.168.10.20 netmask 255.255.255.0 up
```

## 2. Ubuntu backend setup (first time)

Run in an Ubuntu terminal:

```bash
sudo apt update
sudo apt install -y mysql-server mosquitto python3-venv
sudo systemctl enable --now mysql mosquitto
cd ubuntu_server
sudo mysql < schema.sql
```

Create a limited MySQL account, replacing the example password:

```bash
sudo mysql
```

```sql
CREATE USER IF NOT EXISTS 'edgeapp'@'localhost' IDENTIFIED BY 'REPLACE_WITH_YOUR_OWN_PASSWORD';
GRANT SELECT, INSERT, UPDATE ON edge_gateway.* TO 'edgeapp'@'localhost';
EXIT;
```

If this user already exists, you may need `ALTER USER` to reset its password.

Create the Python environment and local config:

```bash
python3 -m venv .venv
source .venv/bin/activate
python -m pip install -r requirements.txt
cp config.ini.example config.ini
chmod 600 config.ini
```

Fill in `config.ini` with the MySQL account and the **existing Mosquitto MQTT account**. Installing Mosquitto does **not** automatically create the `gateway` MQTT account or its remote listener: configure the broker's listener and password authentication for your LAN first.

```bash
python -c 'from common import load_config,mysql_connect; c=mysql_connect(load_config()); print("MySQL OK"); c.close()'
python -m unittest discover -s tests -v
```

**Important:** Stop the old SQLite-ingestion `server.py` before starting `mqtt_ingest.py`. Two consumers sending ACKs for different databases can lead to incorrect board-side `uploaded` flags.

## 3. Cross-build the C gateway

In a new Ubuntu terminal at the repository root:

```bash
cd board_gateway
source /opt/fsl-imx-x11/4.1.15-2.1.0/environment-setup-cortexa7hf-neon-poky-linux-gnueabi
scp -O -o HostKeyAlgorithms=+ssh-rsa root@192.168.10.20:/usr/lib/libsqlite3.so.0.8.6 arm-lib/
./build_arm.sh
file edge_gateway_v32
```

The board-specific ARM SQLite library must be obtained from your own compatible board or SDK. It is not included in the repository. Verify that `file` reports an ARM binary.

Create and edit `board_gateway/gateway.conf` from the example (`config/gateway.conf.example`). Set the MQTT host, credentials, serial device and database path. Never commit your real `gateway.conf`.

## 4. Cross-build the Qt HMI

In the same SDK-enabled terminal:

```bash
cd ../lcd_hmi
./build_qt.sh
file edge_hmi_v4_control
```

This Qt 5.12.9 application uses Linux framebuffer and the board's touch input integration. Another terminal needs to source the ARM SDK again.

## 5. Copy files to the board

From the repository root in Ubuntu:

```bash
scp -O -o HostKeyAlgorithms=+ssh-rsa \
  board_gateway/edge_gateway_v32 \
  board_gateway/gateway.conf \
  lcd_hmi/edge_hmi_v4_control \
  device_scripts/gateway_control.sh \
  root@192.168.10.20:/home/project/
```

The above is for initial deployment. If the board already has a working `gateway.conf` and SQLite history, do not overwrite them when updating the Qt interface. Never delete the board's `data/gateway.db`.

On the board:

```bash
cd /home/project
chmod +x edge_gateway_v32 edge_hmi_v4_control gateway_control.sh
mkdir -p /home/project/data /home/project/photos
sh /home/project/gateway_control.sh status
QT_QPA_PLATFORM=linuxfb:fb=/dev/fb0 ./edge_hmi_v4_control
```

The HMI **does not autostart**. Use its touchscreen buttons to start, stop and restart the separate `edge_gateway_v32` process. Exit any older Qt HMI or camera preview before launching this one.

## 6. Start the backend and browse

In two separate Ubuntu terminals (each in `ubuntu_server`, with `.venv` activated):

```bash
python mqtt_ingest.py       # terminal A
```

```bash
python web_app.py --lan     # terminal B
```

In Windows, open `http://192.168.10.30:5000` if that address is reachable. `--lan` is suitable only for trusted local-network demos.

## 7. Verify persistence

On the board:

```bash
sh /home/project/gateway_control.sh status
sqlite3 /home/project/data/gateway.db "SELECT id,ts_utc,temperature,humidity,uploaded FROM sensor_data ORDER BY id DESC LIMIT 5;"
```

On Ubuntu:

```bash
sudo mysql -e "SELECT seq,DATE_ADD(sampled_at_utc, INTERVAL 8 HOUR) AS beijing_time,temperature,humidity FROM edge_gateway.readings ORDER BY seq DESC LIMIT 10;"
```

`uploaded=1` indicates the board received an application-level ACK after server-side MySQL storage. Browser refreshes do not, on their own, prove that new records were inserted.

## Notes

- The web dashboard is read-only; future menu entries are not implemented features.
- MQTT is plain TCP and Flask is an unauthenticated development server. Do not expose ports to the public Internet.
- Your camera format, touch input, Qt SDK and ARM libraries may require board-specific adjustments.
- See the [verification checklist](ACCEPTANCE.md) and [touchscreen guide (Chinese)](../TOUCH_CONTROL_GUIDE.md).
