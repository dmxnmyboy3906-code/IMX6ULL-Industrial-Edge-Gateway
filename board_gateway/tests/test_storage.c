#include "storage_sqlite.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <sys/stat.h>

int main(void)
{
    const char *path = "/tmp/edge_gateway_v3_test.db";
    unlink(path);
    Storage s;
    assert(storage_open(&s, path) == 0);
    int64_t id1 = storage_save(&s, "imx6ull_01", 24.9, 41.8);
    int64_t id2 = storage_save(&s, "imx6ull_01", 25.0, 41.9);
    assert(id1 > 0 && id2 == id1 + 1);
    storage_close(&s);
    assert(storage_open(&s, path) == 0);
    int64_t id3 = storage_save(&s, "imx6ull_01", 25.1, 42.0);
    assert(id3 == id2 + 1); /* 关闭再打开：ID 继续增长 */
    sqlite3_stmt *q = NULL;
    assert(sqlite3_prepare_v2(s.db, "SELECT COUNT(*) FROM sensor_data", -1, &q, NULL) == SQLITE_OK);
    assert(sqlite3_step(q) == SQLITE_ROW);
    assert(sqlite3_column_int(q, 0) == 3);
    sqlite3_finalize(q);
    storage_close(&s);
    unlink(path);
    puts("SQLite test PASS: saved 3 records, IDs persist across reopen.");
    return 0;
}
