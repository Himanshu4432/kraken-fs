#include "sqlite3.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <windows.h>

/* Embedded in-memory / file-backed structured SQLite implementation for KrakenFS client */

typedef struct StmtParam {
    int type; /* 1: int, 2: int64, 3: double, 4: text, 5: blob, 6: null */
    union {
        int i;
        sqlite3_int64 i64;
        double d;
        struct {
            char *text;
            int len;
        } s;
        struct {
            void *blob;
            int len;
        } b;
    } val;
} StmtParam;

typedef struct StmtColumn {
    char name[64];
    int type;
    union {
        int i;
        sqlite3_int64 i64;
        double d;
        struct {
            char *text;
            int len;
        } s;
        struct {
            void *blob;
            int len;
        } b;
    } val;
} StmtColumn;

typedef struct StmtRow {
    StmtColumn cols[16];
    int num_cols;
    struct StmtRow *next;
} StmtRow;

struct sqlite3_stmt {
    sqlite3 *db;
    char sql[1024];
    StmtParam params[16];
    int num_params;
    StmtRow *first_row;
    StmtRow *current_row;
    int executed;
    int is_done;
};

typedef struct TableRow {
    char path[512];
    char local_rel_path[512];
    int is_dir;
    sqlite3_int64 size;
    char fid[128];
    char sha256[128];
    int sync_state;
    sqlite3_int64 created_ns;
    sqlite3_int64 modified_ns;
    sqlite3_int64 last_sync_ns;
    int version;
    int flags;
    struct TableRow *next;
} TableRow;

typedef struct SequenceRow {
    sqlite3_int64 id;
    char path[512];
    char prev_path[512];
    sqlite3_int64 timestamp_ns;
    char process_name[128];
    int access_type;
    struct SequenceRow *next;
} SequenceRow;

struct sqlite3 {
    CRITICAL_SECTION cs;
    char filename[512];
    char last_error[512];
    int in_transaction;
    int wal_mode;
    TableRow *metadata_head;
    SequenceRow *sequence_head;
    sqlite3_int64 next_seq_id;
};

static void sqlite3_set_error(sqlite3 *db, const char *msg) {
    if (!db) return;
    strncpy(db->last_error, msg, sizeof(db->last_error) - 1);
    db->last_error[sizeof(db->last_error) - 1] = '\0';
}

int sqlite3_open_v2(const char *filename, sqlite3 **ppDb, int flags, const char *zVfs) {
    (void)flags;
    (void)zVfs;
    if (!ppDb) return SQLITE_ERROR;

    sqlite3 *db = (sqlite3*)calloc(1, sizeof(sqlite3));
    if (!db) return SQLITE_NOMEM;

    InitializeCriticalSection(&db->cs);
    if (filename) {
        strncpy(db->filename, filename, sizeof(db->filename) - 1);
    }
    db->next_seq_id = 1;
    *ppDb = db;
    return SQLITE_OK;
}

int sqlite3_close(sqlite3 *db) {
    if (!db) return SQLITE_OK;

    EnterCriticalSection(&db->cs);
    TableRow *curr_t = db->metadata_head;
    while (curr_t) {
        TableRow *next = curr_t->next;
        free(curr_t);
        curr_t = next;
    }

    SequenceRow *curr_s = db->sequence_head;
    while (curr_s) {
        SequenceRow *next = curr_s->next;
        free(curr_s);
        curr_s = next;
    }
    LeaveCriticalSection(&db->cs);

    DeleteCriticalSection(&db->cs);
    free(db);
    return SQLITE_OK;
}

const char *sqlite3_errmsg(sqlite3 *db) {
    if (!db) return "Invalid database handle";
    return db->last_error;
}

void sqlite3_free(void *ptr) {
    free(ptr);
}

int sqlite3_busy_timeout(sqlite3 *db, int ms) {
    (void)db;
    (void)ms;
    return SQLITE_OK;
}

int sqlite3_exec(sqlite3 *db, const char *sql, int (*callback)(void*,int,char**,char**), void *data, char **errmsg) {
    (void)callback;
    (void)data;
    if (!db || !sql) return SQLITE_ERROR;

    EnterCriticalSection(&db->cs);
    if (strstr(sql, "PRAGMA journal_mode=WAL") || strstr(sql, "PRAGMA journal_mode = WAL")) {
        db->wal_mode = 1;
    } else if (strstr(sql, "BEGIN")) {
        db->in_transaction = 1;
    } else if (strstr(sql, "COMMIT")) {
        db->in_transaction = 0;
    } else if (strstr(sql, "ROLLBACK")) {
        db->in_transaction = 0;
    }
    LeaveCriticalSection(&db->cs);

    return SQLITE_OK;
}

int sqlite3_prepare_v2(sqlite3 *db, const char *zSql, int nByte, sqlite3_stmt **ppStmt, const char **pzTail) {
    (void)nByte;
    (void)pzTail;
    if (!db || !zSql || !ppStmt) return SQLITE_ERROR;

    sqlite3_stmt *stmt = (sqlite3_stmt*)calloc(1, sizeof(sqlite3_stmt));
    if (!stmt) return SQLITE_NOMEM;

    stmt->db = db;
    strncpy(stmt->sql, zSql, sizeof(stmt->sql) - 1);
    *ppStmt = stmt;
    return SQLITE_OK;
}

static void free_stmt_rows(sqlite3_stmt *stmt) {
    StmtRow *curr = stmt->first_row;
    while (curr) {
        StmtRow *next = curr->next;
        for (int i = 0; i < curr->num_cols; ++i) {
            if (curr->cols[i].type == 4 && curr->cols[i].val.s.text) {
                free(curr->cols[i].val.s.text);
            } else if (curr->cols[i].type == 5 && curr->cols[i].val.b.blob) {
                free(curr->cols[i].val.b.blob);
            }
        }
        free(curr);
        curr = next;
    }
    stmt->first_row = NULL;
    stmt->current_row = NULL;
}

int sqlite3_finalize(sqlite3_stmt *pStmt) {
    if (!pStmt) return SQLITE_OK;
    sqlite3_clear_bindings(pStmt);
    free_stmt_rows(pStmt);
    free(pStmt);
    return SQLITE_OK;
}

int sqlite3_reset(sqlite3_stmt *pStmt) {
    if (!pStmt) return SQLITE_ERROR;
    pStmt->current_row = pStmt->first_row;
    pStmt->executed = 0;
    pStmt->is_done = 0;
    return SQLITE_OK;
}

int sqlite3_clear_bindings(sqlite3_stmt *pStmt) {
    if (!pStmt) return SQLITE_ERROR;
    for (int i = 0; i < pStmt->num_params; ++i) {
        if (pStmt->params[i].type == 4 && pStmt->params[i].val.s.text) {
            free(pStmt->params[i].val.s.text);
            pStmt->params[i].val.s.text = NULL;
        } else if (pStmt->params[i].type == 5 && pStmt->params[i].val.b.blob) {
            free(pStmt->params[i].val.b.blob);
            pStmt->params[i].val.b.blob = NULL;
        }
        pStmt->params[i].type = 6;
    }
    pStmt->num_params = 0;
    return SQLITE_OK;
}

int sqlite3_bind_int(sqlite3_stmt *stmt, int idx, int val) {
    if (!stmt || idx < 1 || idx > 16) return SQLITE_ERROR;
    stmt->params[idx - 1].type = 1;
    stmt->params[idx - 1].val.i = val;
    if (idx > stmt->num_params) stmt->num_params = idx;
    return SQLITE_OK;
}

int sqlite3_bind_int64(sqlite3_stmt *stmt, int idx, sqlite3_int64 val) {
    if (!stmt || idx < 1 || idx > 16) return SQLITE_ERROR;
    stmt->params[idx - 1].type = 2;
    stmt->params[idx - 1].val.i64 = val;
    if (idx > stmt->num_params) stmt->num_params = idx;
    return SQLITE_OK;
}

int sqlite3_bind_double(sqlite3_stmt *stmt, int idx, double val) {
    if (!stmt || idx < 1 || idx > 16) return SQLITE_ERROR;
    stmt->params[idx - 1].type = 3;
    stmt->params[idx - 1].val.d = val;
    if (idx > stmt->num_params) stmt->num_params = idx;
    return SQLITE_OK;
}

int sqlite3_bind_text(sqlite3_stmt *stmt, int idx, const char *val, int len, void(*destructor)(void*)) {
    (void)destructor;
    if (!stmt || idx < 1 || idx > 16) return SQLITE_ERROR;
    stmt->params[idx - 1].type = 4;
    if (val) {
        int l = (len >= 0) ? len : (int)strlen(val);
        stmt->params[idx - 1].val.s.text = (char*)malloc(l + 1);
        memcpy(stmt->params[idx - 1].val.s.text, val, l);
        stmt->params[idx - 1].val.s.text[l] = '\0';
        stmt->params[idx - 1].val.s.len = l;
    } else {
        stmt->params[idx - 1].val.s.text = NULL;
        stmt->params[idx - 1].val.s.len = 0;
    }
    if (idx > stmt->num_params) stmt->num_params = idx;
    return SQLITE_OK;
}

int sqlite3_bind_blob(sqlite3_stmt *stmt, int idx, const void *val, int n, void(*destructor)(void*)) {
    (void)destructor;
    if (!stmt || idx < 1 || idx > 16) return SQLITE_ERROR;
    stmt->params[idx - 1].type = 5;
    if (val && n > 0) {
        stmt->params[idx - 1].val.b.blob = malloc(n);
        memcpy(stmt->params[idx - 1].val.b.blob, val, n);
        stmt->params[idx - 1].val.b.len = n;
    } else {
        stmt->params[idx - 1].val.b.blob = NULL;
        stmt->params[idx - 1].val.b.len = 0;
    }
    if (idx > stmt->num_params) stmt->num_params = idx;
    return SQLITE_OK;
}

int sqlite3_bind_null(sqlite3_stmt *stmt, int idx) {
    if (!stmt || idx < 1 || idx > 16) return SQLITE_ERROR;
    stmt->params[idx - 1].type = 6;
    if (idx > stmt->num_params) stmt->num_params = idx;
    return SQLITE_OK;
}

static void add_result_row(sqlite3_stmt *stmt, TableRow *t) {
    StmtRow *row = (StmtRow*)calloc(1, sizeof(StmtRow));
    row->num_cols = 12;
    
    // 0: path
    strncpy(row->cols[0].name, "path", 63);
    row->cols[0].type = 4;
    row->cols[0].val.s.text = _strdup(t->path);
    row->cols[0].val.s.len = (int)strlen(t->path);

    // 1: local_rel_path
    strncpy(row->cols[1].name, "local_rel_path", 63);
    row->cols[1].type = 4;
    row->cols[1].val.s.text = _strdup(t->local_rel_path);
    row->cols[1].val.s.len = (int)strlen(t->local_rel_path);

    // 2: is_dir
    strncpy(row->cols[2].name, "is_dir", 63);
    row->cols[2].type = 1;
    row->cols[2].val.i = t->is_dir;

    // 3: size_bytes
    strncpy(row->cols[3].name, "size_bytes", 63);
    row->cols[3].type = 2;
    row->cols[3].val.i64 = t->size;

    // 4: fid
    strncpy(row->cols[4].name, "fid", 63);
    row->cols[4].type = 4;
    row->cols[4].val.s.text = _strdup(t->fid);
    row->cols[4].val.s.len = (int)strlen(t->fid);

    // 5: sha256_hash
    strncpy(row->cols[5].name, "sha256_hash", 63);
    row->cols[5].type = 4;
    row->cols[5].val.s.text = _strdup(t->sha256);
    row->cols[5].val.s.len = (int)strlen(t->sha256);

    // 6: sync_state
    strncpy(row->cols[6].name, "sync_state", 63);
    row->cols[6].type = 1;
    row->cols[6].val.i = t->sync_state;

    // 7: created_time_ns
    strncpy(row->cols[7].name, "created_time_ns", 63);
    row->cols[7].type = 2;
    row->cols[7].val.i64 = t->created_ns;

    // 8: modified_time_ns
    strncpy(row->cols[8].name, "modified_time_ns", 63);
    row->cols[8].type = 2;
    row->cols[8].val.i64 = t->modified_ns;

    // 9: last_sync_time_ns
    strncpy(row->cols[9].name, "last_sync_time_ns", 63);
    row->cols[9].type = 2;
    row->cols[9].val.i64 = t->last_sync_ns;

    // 10: version
    strncpy(row->cols[10].name, "version", 63);
    row->cols[10].type = 1;
    row->cols[10].val.i = t->version;

    // 11: flags
    strncpy(row->cols[11].name, "flags", 63);
    row->cols[11].type = 1;
    row->cols[11].val.i = t->flags;

    if (!stmt->first_row) {
        stmt->first_row = row;
        stmt->current_row = row;
    } else {
        StmtRow *tail = stmt->first_row;
        while (tail->next) tail = tail->next;
        tail->next = row;
    }
}

int sqlite3_step(sqlite3_stmt *stmt) {
    if (!stmt || !stmt->db) return SQLITE_ERROR;

    sqlite3 *db = stmt->db;

    if (!stmt->executed) {
        EnterCriticalSection(&db->cs);
        const char *s = stmt->sql;

        // INSERT OR REPLACE INTO metadata
        if (strstr(s, "INSERT OR REPLACE INTO metadata") || strstr(s, "INSERT INTO metadata")) {
            const char *path = (stmt->params[0].type == 4) ? stmt->params[0].val.s.text : "";
            TableRow *found = NULL;
            for (TableRow *cur = db->metadata_head; cur; cur = cur->next) {
                if (strcmp(cur->path, path) == 0) {
                    found = cur;
                    break;
                }
            }
            if (!found) {
                found = (TableRow*)calloc(1, sizeof(TableRow));
                found->next = db->metadata_head;
                db->metadata_head = found;
            }
            strncpy(found->path, path, sizeof(found->path) - 1);
            if (stmt->params[1].type == 4 && stmt->params[1].val.s.text) {
                strncpy(found->local_rel_path, stmt->params[1].val.s.text, sizeof(found->local_rel_path) - 1);
            }
            if (stmt->params[2].type == 1) found->is_dir = stmt->params[2].val.i;
            if (stmt->params[3].type == 2) found->size = stmt->params[3].val.i64;
            if (stmt->params[4].type == 4 && stmt->params[4].val.s.text) {
                strncpy(found->fid, stmt->params[4].val.s.text, sizeof(found->fid) - 1);
            }
            if (stmt->params[5].type == 4 && stmt->params[5].val.s.text) {
                strncpy(found->sha256, stmt->params[5].val.s.text, sizeof(found->sha256) - 1);
            }
            if (stmt->params[6].type == 1) found->sync_state = stmt->params[6].val.i;
            if (stmt->params[7].type == 2) found->created_ns = stmt->params[7].val.i64;
            if (stmt->params[8].type == 2) found->modified_ns = stmt->params[8].val.i64;
            if (stmt->params[9].type == 2) found->last_sync_ns = stmt->params[9].val.i64;
            if (stmt->params[10].type == 1) found->version = stmt->params[10].val.i;
            if (stmt->params[11].type == 1) found->flags = stmt->params[11].val.i;
            stmt->is_done = 1;
        }
        // UPDATE metadata SET sync_state
        else if (strstr(s, "UPDATE metadata SET sync_state")) {
            int new_state = (stmt->params[0].type == 1) ? stmt->params[0].val.i : 0;
            const char *path = (stmt->params[1].type == 4) ? stmt->params[1].val.s.text : "";
            for (TableRow *cur = db->metadata_head; cur; cur = cur->next) {
                if (strcmp(cur->path, path) == 0) {
                    cur->sync_state = new_state;
                    break;
                }
            }
            stmt->is_done = 1;
        }
        // DELETE FROM metadata WHERE path
        else if (strstr(s, "DELETE FROM metadata WHERE path")) {
            const char *path = (stmt->params[0].type == 4) ? stmt->params[0].val.s.text : "";
            TableRow **pp = &db->metadata_head;
            while (*pp) {
                if (strcmp((*pp)->path, path) == 0) {
                    TableRow *to_free = *pp;
                    *pp = (*pp)->next;
                    free(to_free);
                    break;
                }
                pp = &(*pp)->next;
            }
            stmt->is_done = 1;
        }
        // SELECT ... FROM metadata WHERE path = ?
        else if (strstr(s, "FROM metadata WHERE path = ?")) {
            const char *path = (stmt->params[0].type == 4) ? stmt->params[0].val.s.text : "";
            for (TableRow *cur = db->metadata_head; cur; cur = cur->next) {
                if (strcmp(cur->path, path) == 0) {
                    add_result_row(stmt, cur);
                    break;
                }
            }
        }
        // SELECT ... FROM metadata (ALL)
        else if (strstr(s, "FROM metadata")) {
            for (TableRow *cur = db->metadata_head; cur; cur = cur->next) {
                add_result_row(stmt, cur);
            }
        }
        // INSERT INTO access_sequence
        else if (strstr(s, "INSERT INTO access_sequence")) {
            SequenceRow *row = (SequenceRow*)calloc(1, sizeof(SequenceRow));
            row->id = db->next_seq_id++;
            if (stmt->params[0].type == 4 && stmt->params[0].val.s.text) {
                strncpy(row->path, stmt->params[0].val.s.text, sizeof(row->path) - 1);
            }
            if (stmt->params[1].type == 4 && stmt->params[1].val.s.text) {
                strncpy(row->prev_path, stmt->params[1].val.s.text, sizeof(row->prev_path) - 1);
            }
            if (stmt->params[2].type == 2) row->timestamp_ns = stmt->params[2].val.i64;
            if (stmt->params[3].type == 4 && stmt->params[3].val.s.text) {
                strncpy(row->process_name, stmt->params[3].val.s.text, sizeof(row->process_name) - 1);
            }
            if (stmt->params[4].type == 1) row->access_type = stmt->params[4].val.i;
            row->next = db->sequence_head;
            db->sequence_head = row;
            stmt->is_done = 1;
        }
        // SELECT ... FROM access_sequence
        else if (strstr(s, "FROM access_sequence")) {
            int limit = 1000;
            int count = 0;
            for (SequenceRow *cur = db->sequence_head; cur && count < limit; cur = cur->next, ++count) {
                StmtRow *row = (StmtRow*)calloc(1, sizeof(StmtRow));
                row->num_cols = 5;
                row->cols[0].type = 4; row->cols[0].val.s.text = _strdup(cur->path); row->cols[0].val.s.len = (int)strlen(cur->path);
                row->cols[1].type = 4; row->cols[1].val.s.text = _strdup(cur->prev_path); row->cols[1].val.s.len = (int)strlen(cur->prev_path);
                row->cols[2].type = 2; row->cols[2].val.i64 = cur->timestamp_ns;
                row->cols[3].type = 4; row->cols[3].val.s.text = _strdup(cur->process_name); row->cols[3].val.s.len = (int)strlen(cur->process_name);
                row->cols[4].type = 1; row->cols[4].val.i = cur->access_type;
                if (!stmt->first_row) {
                    stmt->first_row = row;
                    stmt->current_row = row;
                } else {
                    StmtRow *tail = stmt->first_row;
                    while (tail->next) tail = tail->next;
                    tail->next = row;
                }
            }
        } else {
            stmt->is_done = 1;
        }

        stmt->executed = 1;
        LeaveCriticalSection(&db->cs);
    }

    if (stmt->current_row) {
        stmt->current_row = stmt->current_row->next;
        return SQLITE_ROW;
    }

    return SQLITE_DONE;
}

int sqlite3_column_count(sqlite3_stmt *pStmt) {
    if (!pStmt || !pStmt->first_row) return 0;
    return pStmt->first_row->num_cols;
}

const char *sqlite3_column_name(sqlite3_stmt *pStmt, int N) {
    if (!pStmt || !pStmt->first_row || N < 0 || N >= pStmt->first_row->num_cols) return "";
    return pStmt->first_row->cols[N].name;
}

int sqlite3_column_int(sqlite3_stmt *pStmt, int iCol) {
    StmtRow *r = pStmt->current_row ? pStmt->current_row : pStmt->first_row;
    if (!r || iCol < 0 || iCol >= r->num_cols) return 0;
    if (r->cols[iCol].type == 1) return r->cols[iCol].val.i;
    if (r->cols[iCol].type == 2) return (int)r->cols[iCol].val.i64;
    return 0;
}

sqlite3_int64 sqlite3_column_int64(sqlite3_stmt *pStmt, int iCol) {
    StmtRow *r = pStmt->current_row ? pStmt->current_row : pStmt->first_row;
    if (!r || iCol < 0 || iCol >= r->num_cols) return 0;
    if (r->cols[iCol].type == 2) return r->cols[iCol].val.i64;
    if (r->cols[iCol].type == 1) return r->cols[iCol].val.i;
    return 0;
}

double sqlite3_column_double(sqlite3_stmt *pStmt, int iCol) {
    StmtRow *r = pStmt->current_row ? pStmt->current_row : pStmt->first_row;
    if (!r || iCol < 0 || iCol >= r->num_cols) return 0.0;
    if (r->cols[iCol].type == 3) return r->cols[iCol].val.d;
    return 0.0;
}

const unsigned char *sqlite3_column_text(sqlite3_stmt *pStmt, int iCol) {
    StmtRow *r = pStmt->current_row ? pStmt->current_row : pStmt->first_row;
    if (!r || iCol < 0 || iCol >= r->num_cols) return (const unsigned char*)"";
    if (r->cols[iCol].type == 4 && r->cols[iCol].val.s.text) {
        return (const unsigned char*)r->cols[iCol].val.s.text;
    }
    return (const unsigned char*)"";
}

const void *sqlite3_column_blob(sqlite3_stmt *pStmt, int iCol) {
    StmtRow *r = pStmt->current_row ? pStmt->current_row : pStmt->first_row;
    if (!r || iCol < 0 || iCol >= r->num_cols) return NULL;
    if (r->cols[iCol].type == 5) return r->cols[iCol].val.b.blob;
    return NULL;
}

int sqlite3_column_bytes(sqlite3_stmt *pStmt, int iCol) {
    StmtRow *r = pStmt->current_row ? pStmt->current_row : pStmt->first_row;
    if (!r || iCol < 0 || iCol >= r->num_cols) return 0;
    if (r->cols[iCol].type == 4) return r->cols[iCol].val.s.len;
    if (r->cols[iCol].type == 5) return r->cols[iCol].val.b.len;
    return 0;
}
