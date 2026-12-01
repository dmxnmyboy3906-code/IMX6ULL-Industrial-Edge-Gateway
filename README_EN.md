# I.MX6ULL Industrial IoT Edge Gateway

[中文](README.md) | [English](README_EN.md)

I built this project on an **ALIENTEK I.MX6ULL development board** to collect temperature and humidity readings and view them from a touchscreen or a browser. It started as a simple RS485 sensor test. I then added local storage, offline retry, an MQTT-to-MySQL backend, a three-page Qt HMI, and a small web dashboard.

This is a **hands-on embedded Linux project tested on a development board and a local network**, not production-ready industrial software.

## What it does

- **RS485 / Modbus RTU:** A Linux C application reads a temperature/humidity sensor through `/dev/ttymxc2`, roughly every two seconds by default.
- **SQLite on the board:** Samples are saved to eMMC before network delivery. Readings remain available if the network is down.
- **MQTT with application-level acknowledgement:** Pending samples are retried. After the Ubuntu service commits a record to MySQL, it sends a `stored` ACK; the board then updates its local `uploaded` flag.
- **Qt 5.12.9 touchscreen (V4.2):** Live readings and trends, CPU/memory/system information, an OV5640 camera preview with BMP snapshots, and buttons to **start, stop or restart the acquisition process**.
- **MySQL + Flask web dashboard:** Latest readings, history charts, sample count and recent records, refreshed about every three seconds in the browser.

The touchscreen is **started manually from the board terminal**. Boot-time autostart is not configured. The web dashboard is currently read-only; device management, alarm history and remote control are not implemented.

## Data flow

```text
RS485 temperature / humidity sensor
                │ Modbus RTU
                ▼
I.MX6ULL: edge_gateway_v32 (Linux C)
    ├── SQLite on eMMC (save first, replay later)
    ├── UDP 127.0.0.1:5678 ──► Qt LCD V4.2 (three views + process controls)
    └── MQTT telemetry ───────► Ubuntu Mosquitto
                                          │
                                    mqtt_ingest.py
                                          │ commit
                                          ▼
                                      MySQL readings
                                          │
                    MQTT `stored` ACK ◄───┘
                              │
                    local uploaded = 1

Browser ◄── HTTP ── Flask web_app.py ◄── MySQL query
```

The separation is intentional: the C gateway owns the serial port, database and MQTT connection, while Qt focuses on displaying data and calling a fixed control script. Switching HMI pages does not restart sensor acquisition.

## Repository layout

| Directory | Purpose |
| --- | --- |
| [`board_gateway/`](board_gateway/) | Linux C, Modbus, SQLite, MQTT, ACK/replay logic |
| [`lcd_hmi/`](lcd_hmi/) | Qt V4.2 touchscreen, system view, OV5640 preview |
| [`device_scripts/`](device_scripts/) | Safe, fixed-action `gateway_control.sh` |
| [`ubuntu_server/`](ubuntu_server/) | MQTT ingestion, MySQL, Flask API and web frontend |
| [`docs/`](docs/) | Setup, verification notes and project images |

## Hardware and software

- **Board:** ALIENTEK I.MX6ULL eMMC, 7-inch 1024×600 LCD, RS485 Modbus temperature/humidity sensor and OV5640 camera.
- **Board software:** Embedded Linux, C, SQLite, Qt 5.12.9, V4L2. The sample source expects `/dev/ttymxc2` and `/dev/video1`; verify these on your board.
- **Backend:** Ubuntu (VMware in my setup), Mosquitto, MySQL, Python 3, Paho MQTT and Flask.
- **Client:** A browser on Windows or another machine that can reach the Ubuntu host.

A matching ARM/Poky Qt SDK is needed to build the board software. **Precompiled ARM binaries, SDK packages, database files, actual credentials and board-specific dynamic libraries are not included.**

## Quick run (after first-time setup)

The following uses example IPs: board `192.168.10.20`, Ubuntu `192.168.10.30`. Adjust them to your LAN. For the full installation and build procedure, see [deployment instructions (Chinese)](docs/DEPLOY_CN.md) or [deployment instructions (English)](docs/DEPLOY_EN.md).

1. On Ubuntu, start the system services:

   ```bash
   sudo systemctl start mysql mosquitto
   ```

2. In **Ubuntu terminal A**, start MQTT ingestion:

   ```bash
   cd ubuntu_server
   source .venv/bin/activate
   python mqtt_ingest.py
   ```

3. In **Ubuntu terminal B**, start the read-only web service:

   ```bash
   cd ubuntu_server
   source .venv/bin/activate
   python web_app.py --lan
   ```

4. On the **board's serial terminal**, start the Qt interface manually:

   ```bash
   cd /home/project
   QT_QPA_PLATFORM=linuxfb:fb=/dev/fb0 ./edge_hmi_v4_control
   ```

   Tap **Start** on the LCD to launch acquisition. To keep the terminal available, redirect output and append `&` to the command.

5. In your Windows browser, visit `http://192.168.10.30:5000` if that Ubuntu address is reachable.

To view recent records directly in MySQL:

```sql
SELECT seq,
       DATE_ADD(sampled_at_utc, INTERVAL 8 HOUR) AS beijing_time,
       temperature, humidity
FROM edge_gateway.readings
ORDER BY seq DESC LIMIT 10;
```

## How I tested it

- Start, stop and restart acquisition from the LCD, then check the process state on the board.
- Confirm SQLite `uploaded=0` records become `uploaded=1` after MySQL commit and MQTT ACK.
- Disconnect the board from the network, continue storing locally, reconnect and check replay and deduplication.
- Compare the touchscreen and browser readings; a short delay is expected because MQTT ingestion and browser polling are separate steps.

See the [verification checklist](docs/ACCEPTANCE.md). **Correct board and server time matters:** the databases store UTC, while the web interface formats dates for China Standard Time (UTC+8).

## Screenshots and photos

I have not added hardware photos to this repository yet. A list of the [recommended real-life photos and UI screenshots](docs/images/README.md) is included; images from other hardware setups are not presented as my own.

## Known limitations

- **Local-network demo only:** MQTT uses unencrypted TCP; Flask is a development server with no web login. Do not expose MQTT, Flask or MySQL ports directly to the Internet.
- The browser cannot remotely control the buzzer, camera or gateway process.
- Camera preview depends on the board's V4L2 driver and the pixel format it supports.
- The simple single-threaded gateway may temporarily delay sampling during network reconnection; it is not a real-time guarantee.

The core goal is to connect **physical sensing, embedded Linux applications, local persistence, network transport and a usable browser interface** into one working system. Touchscreen process control is documented in [TOUCH_CONTROL_GUIDE.md](TOUCH_CONTROL_GUIDE.md).
