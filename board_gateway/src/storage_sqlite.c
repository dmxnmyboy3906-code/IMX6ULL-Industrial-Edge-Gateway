/*
 * V3 第一课：SQLite 持久化存储。
 * 每次收到温湿度，都用预编译的 INSERT 写入 /home/project/data/gateway.db。
 * 暂时不把 uploaded 改成 1，因为旧版 MQTT QoS 0 没有服务器落库确认。
 */
#define _POSIX_C_SOURCE 200809L
#include "storage_sqlite.h"
#include <stdio.h>
#include <string.h>
#include <time.h>

int storage_open(Storage *s, const char *path)
{
    memset(s, 0, sizeof(*s));

    /* sqlite3_open: 如果文件不存在，就创建 SQLite 数据库文件。 */
    if (sqlite3_open(path, &s->db) != SQLITE_OK) {
        fprintf(stderr, "SQLite open failed: %s\n", sqlite3_errmsg(s->db));
        storage_close(s);
        return -1;
    }

    /* 允许 Qt/命令行偶尔读取数据库时等待锁释放，而不是立即失败。 */
    sqlite3_busy_timeout(s->db, 3000);

    /*
     * 对初学者，先使用 DELETE 日志模式：关闭数据库后通常只有一个 .db 文件。
     * FULL 同步策略优先保证持久性，代价是每条记录落盘较慢。
     * 不是断电零风险保证，仍需正常关机和可靠供电。
     */
    const char *schema =
        "PRAGMA journal_mode=DELETE;"
        "PRAGMA synchronous=FULL;"
        "CREATE TABLE IF NOT EXISTS sensor_data ("
        " id INTEGER PRIMARY KEY AUTOINCREMENT,"
        " device_id TEXT NOT NULL,"
        " ts_epoch INTEGER NOT NULL,"
        " ts_utc TEXT NOT NULL,"
        " temperature REAL NOT NULL,"
        " humidity REAL NOT NULL,"
        " uploaded INTEGER NOT NULL DEFAULT 0"
        " CHECK(uploaded IN (0, 1))"
        ");"
        "CREATE INDEX IF NOT EXISTS idx_sensor_time "
        "ON sensor_data(ts_epoch);";

    char *error = NULL;
    if (sqlite3_exec(s->db, schema, NULL, NULL, &error) != SQLITE_OK) {
        fprintf(stderr, "SQLite create table failed: %s\n", error ? error : "unknown");
        sqlite3_free(error);
        storage_close(s);
        return -1;
    }

    /*
     * ? 是占位符：SQL 与数据分开处理，避免自己拼接字符串引起错误。
     * 一次准备，循环中多次执行，效率也比反复编译 SQL 高。
     */
    const char *sql =
        "INSERT INTO sensor_data"
        " (device_id, ts_epoch, ts_utc, temperature, humidity, uploaded)"
        " VALUES (?1, ?2, ?3, ?4, ?5, 0);";
    if (sqlite3_prepare_v2(s->db, sql, -1, &s->insert, NULL) != SQLITE_OK) {
        fprintf(stderr, "SQLite prepare failed: %s\n", sqlite3_errmsg(s->db));
        storage_close(s);
        return -1;
    }
    /* 数据已经提交后，按自增 ID 找最早的待确认记录。 */
    const char *pending_sql =
        "SELECT id,device_id,ts_utc,temperature,humidity "
        "FROM sensor_data WHERE uploaded=0 ORDER BY id ASC LIMIT 1;";
    if (sqlite3_prepare_v2(s->db, pending_sql, -1, &s->select_pending, NULL) != SQLITE_OK) {
        fprintf(stderr, "SQLite pending query prepare failed: %s\n", sqlite3_errmsg(s->db));
        storage_close(s);
        return -1;
    }

    /* 用设备 ID 和记录 ID 双重定位，避免误改其他设备的记录。 */
    const char *ack_sql =
        "UPDATE sensor_data SET uploaded=1 "
        "WHERE id=?1 AND device_id=?2 AND uploaded=0;";
    if (sqlite3_prepare_v2(s->db, ack_sql, -1, &s->mark_uploaded, NULL) != SQLITE_OK) {
        fprintf(stderr, "SQLite ACK prepare failed: %s\n", sqlite3_errmsg(s->db));
        storage_close(s);
        return -1;
    }
    return 0;
}

int64_t storage_save(Storage *s, const char *device_id,
                     double temperature, double humidity)
{
    /* 系统已校准时间：用 UTC 存储，界面显示时再转为北京时间。 */
    time_t now = time(NULL);
    struct tm utc;
    char stamp[32];
    if (now == (time_t)-1 || gmtime_r(&now, &utc) == NULL ||
        strftime(stamp, sizeof(stamp), "%Y-%m-%dT%H:%M:%SZ", &utc) == 0)
        return -1;

    sqlite3_reset(s->insert);
    sqlite3_clear_bindings(s->insert);

    /* 把 C 语言里的变量依次填进 SQL 的 ?1～?5。 */
    sqlite3_bind_text(s->insert, 1, device_id, -1, SQLITE_TRANSIENT);
    sqlite3_bind_int64(s->insert, 2, (sqlite3_int64)now);
    sqlite3_bind_text(s->insert, 3, stamp, -1, SQLITE_TRANSIENT);
    sqlite3_bind_double(s->insert, 4, temperature);
    sqlite3_bind_double(s->insert, 5, humidity);

    /* sqlite3_step: 真正执行 INSERT；SQLITE_DONE 表示执行完成。 */
    if (sqlite3_step(s->insert) != SQLITE_DONE) {
        fprintf(stderr, "SQLite insert failed: %s\n", sqlite3_errmsg(s->db));
        sqlite3_reset(s->insert);
        return -1;
    }

    /* SQLite 自增 id 会跨重启递增，可作为网关消息的 seq。 */
    int64_t id = (int64_t)sqlite3_last_insert_rowid(s->db);
    sqlite3_reset(s->insert);
    return id;
}

/* 读取最早的一条待确认记录；读取后要复制出来，不能保留 SQLite 内部指针。 */
int storage_next_pending(Storage *s, PendingSample *sample)
{
    sqlite3_reset(s->select_pending);
    int rc = sqlite3_step(s->select_pending);
    if (rc == SQLITE_DONE) {
        sqlite3_reset(s->select_pending);
        return 0;
    }
    if (rc != SQLITE_ROW) {
        fprintf(stderr, "SQLite select pending failed: %s\n", sqlite3_errmsg(s->db));
        sqlite3_reset(s->select_pending);
        return -1;
    }
    memset(sample, 0, sizeof(*sample));
    sample->id = (int64_t)sqlite3_column_int64(s->select_pending, 0);
    const unsigned char *dev = sqlite3_column_text(s->select_pending, 1);
    const unsigned char *utc = sqlite3_column_text(s->select_pending, 2);
    if (!dev || !utc || strlen((const char *)dev) >= sizeof(sample->device_id) ||
        strlen((const char *)utc) >= sizeof(sample->ts_utc)) {
        sqlite3_reset(s->select_pending);
        return -1;
    }
    snprintf(sample->device_id, sizeof(sample->device_id), "%s", dev);
    snprintf(sample->ts_utc, sizeof(sample->ts_utc), "%s", utc);
    sample->temperature = sqlite3_column_double(s->select_pending, 3);
    sample->humidity = sqlite3_column_double(s->select_pending, 4);
    sqlite3_reset(s->select_pending);
    return 1;
}

/* 只有应用层 ACK status=stored 到达后才调用，永不凭 send() 成功就标记。 */
int storage_mark_uploaded(Storage *s, const char *device_id, int64_t id)
{
    sqlite3_reset(s->mark_uploaded);
    sqlite3_clear_bindings(s->mark_uploaded);
    sqlite3_bind_int64(s->mark_uploaded, 1, (sqlite3_int64)id);
    sqlite3_bind_text(s->mark_uploaded, 2, device_id, -1, SQLITE_TRANSIENT);
    if (sqlite3_step(s->mark_uploaded) != SQLITE_DONE) {
        fprintf(stderr, "SQLite mark uploaded failed: %s\n", sqlite3_errmsg(s->db));
        sqlite3_reset(s->mark_uploaded);
        return -1;
    }
    int changed = sqlite3_changes(s->db);
    sqlite3_reset(s->mark_uploaded);
    return changed > 0 ? 1 : 0;
}

void storage_close(Storage *s)
{
    if (s->mark_uploaded) sqlite3_finalize(s->mark_uploaded);
    if (s->select_pending) sqlite3_finalize(s->select_pending);
    s->mark_uploaded = NULL;
    s->select_pending = NULL;
    if (s->insert) sqlite3_finalize(s->insert);
    s->insert = NULL;
    if (s->db) sqlite3_close(s->db);
    s->db = NULL;
}
