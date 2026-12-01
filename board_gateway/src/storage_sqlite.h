#ifndef STORAGE_SQLITE_H
#define STORAGE_SQLITE_H

/* 让主程序只知道数据库提供了哪些功能，而不用关心 SQL 细节。 */
#include <stdint.h>
#include "sqlite3.h"

typedef struct {
    sqlite3 *db;           /* 数据库连接 */
    sqlite3_stmt *insert;         /* 预先编译好的 INSERT 语句 */
    sqlite3_stmt *select_pending; /* 查询待上传数据 */
    sqlite3_stmt *mark_uploaded;  /* 确认后更新 uploaded */
} Storage;

/* 打开或创建数据库、创建表。失败时返回 -1。 */
int storage_open(Storage *s, const char *path);

/* 把一条采样写入 eMMC；成功返回行 ID（正整数），失败返回 -1。 */
int64_t storage_save(Storage *s, const char *device_id,
                     double temperature, double humidity);

/* 一条待补传的记录。ts_utc 是原始采样时间，不是补传时间。 */
typedef struct {
    int64_t id;
    char device_id[65];
    char ts_utc[32];
    double temperature;
    double humidity;
} PendingSample;

/* 获取最旧的 uploaded=0 记录：1=找到，0=没有，-1=出错。 */
int storage_next_pending(Storage *s, PendingSample *sample);

/* 收到 Python 服务端入库 ACK 后标记 uploaded=1。1=更新，0=未更新，-1=异常。 */
int storage_mark_uploaded(Storage *s, const char *device_id, int64_t id);

/* 释放 SQL 对象与数据库连接。 */
void storage_close(Storage *s);

#endif
