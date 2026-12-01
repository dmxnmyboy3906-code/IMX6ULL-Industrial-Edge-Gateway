# V3：V2 的 RS485 + MQTT + Qt/UDP 不变，新增 SQLite 模块。
# 开发板系统已确认有 /usr/lib/libsqlite3.so.0.8.6。
# 使用与板卡配套的正点原子 Poky ARM SDK，动态链接 SQLite。
# 运行 make 前应 source SDK 环境；CC 和 CFLAGS 由 SDK 自动提供。
# 链接库可以通过从板卡复制的 arm-lib/libsqlite3.so 提供。

SQLITE_LIB_DIR ?= arm-lib
V3_SRC = src/main.c src/sensor_modbus.c src/mqtt_simple.c src/local_udp.c src/storage_sqlite.c
V3_HEADERS = src/storage_sqlite.h src/sensor_modbus.h src/mqtt_simple.h src/local_udp.h include/sqlite3.h

.PHONY: all clean host-test
all: edge_gateway_v32

edge_gateway_v32: $(V3_SRC) $(V3_HEADERS)
	$(CC) $(CFLAGS) -O2 -Wall -Wextra -std=gnu99 -Iinclude $(V3_SRC) -o $@ -L$(SQLITE_LIB_DIR) -lsqlite3 $(LDFLAGS)

# Ubuntu 本机单元测试，不能作为开发板可执行文件
host-test:
	gcc -O2 -Wall -Wextra -std=gnu99 -Iinclude -Isrc \
	    tests/test_storage.c src/storage_sqlite.c -o tests/test_storage -lsqlite3
	./tests/test_storage

clean:
	rm -f edge_gateway_v32 tests/test_storage
