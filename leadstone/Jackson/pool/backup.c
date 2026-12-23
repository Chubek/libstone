#include "dombuild/service_internal.h"

int dbld_pool_backup(dbld_store *s, const char *destination) {
    sqlite3 *out = NULL;
    if (!destination || sqlite3_open(destination, &out) != SQLITE_OK) {
        if (out) sqlite3_close(out);
        return dbld_fail(s, "cannot open backup destination");
    }
    sqlite3_backup *backup = sqlite3_backup_init(out, "main", s->db, "main");
    int rc = backup ? sqlite3_backup_step(backup, -1) : SQLITE_ERROR;
    if (backup) sqlite3_backup_finish(backup);
    sqlite3_close(out);
    return rc == SQLITE_DONE ? 0 : dbld_fail(s, "catalogue backup failed (%d)", rc);
}
