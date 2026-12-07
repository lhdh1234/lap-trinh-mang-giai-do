#include "conquest/accounts.h"
#include "conquest/lobby_proto.h"
#include <errno.h>
#include <sodium.h>
#include <sqlite3.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>

struct Accounts {
    sqlite3 *db;
    sqlite3_stmt *ins, *sel, *cnt;
    unsigned long long ops;
    size_t mem;
    char dummy_hash[crypto_pwhash_STRBYTES];   /* verified against when the user does not exist */
};

static void set_err(char *err, size_t cap, const char *msg) { if (err && cap) snprintf(err, cap, "%s", msg); }

static void mkdir_parent(const char *path) {
    char buf[512];
    snprintf(buf, sizeof(buf), "%s", path);
    char *slash = strrchr(buf, '/');
    if (!slash) return;
    *slash = 0;
    for (char *p = buf + 1; *p; p++) if (*p == '/') { *p = 0; mkdir(buf, 0755); *p = '/'; }
    mkdir(buf, 0755);
}

Accounts *accounts_open(const char *path, unsigned long long ops, size_t mem, char *err, size_t errcap) {
    if (sodium_init() < 0) { set_err(err, errcap, "libsodium init failed"); return NULL; }
    Accounts *a = calloc(1, sizeof(*a));
    if (!a) return NULL;
    a->ops = ops ? ops : crypto_pwhash_OPSLIMIT_INTERACTIVE;
    a->mem = mem ? mem : crypto_pwhash_MEMLIMIT_INTERACTIVE;
    if (strcmp(path, ":memory:") != 0) mkdir_parent(path);
    if (sqlite3_open(path, &a->db) != SQLITE_OK) { set_err(err, errcap, sqlite3_errmsg(a->db)); accounts_close(a); return NULL; }
    sqlite3_busy_timeout(a->db, 2000);
    const char *schema =
        "CREATE TABLE IF NOT EXISTS users ("
        " id INTEGER PRIMARY KEY AUTOINCREMENT,"
        " username TEXT NOT NULL UNIQUE COLLATE NOCASE,"
        " pwhash TEXT NOT NULL,"
        " created INTEGER NOT NULL);";
    char *msg = NULL;
    if (sqlite3_exec(a->db, schema, NULL, NULL, &msg) != SQLITE_OK) { set_err(err, errcap, msg ? msg : "schema"); sqlite3_free(msg); accounts_close(a); return NULL; }
    if (sqlite3_prepare_v2(a->db, "INSERT INTO users(username, pwhash, created) VALUES(?1, ?2, ?3)", -1, &a->ins, NULL) != SQLITE_OK ||
        sqlite3_prepare_v2(a->db, "SELECT id, username, pwhash FROM users WHERE username = ?1", -1, &a->sel, NULL) != SQLITE_OK ||
        sqlite3_prepare_v2(a->db, "SELECT COUNT(*) FROM users", -1, &a->cnt, NULL) != SQLITE_OK) {
        set_err(err, errcap, sqlite3_errmsg(a->db)); accounts_close(a); return NULL;
    }
    static const char dummy_pw[] = "not-a-real-password";
    if (crypto_pwhash_str(a->dummy_hash, dummy_pw, sizeof(dummy_pw) - 1, a->ops, a->mem) != 0) { set_err(err, errcap, "out of memory for password hashing"); accounts_close(a); return NULL; }
    return a;
}

void accounts_close(Accounts *a) {
    if (!a) return;
    sqlite3_finalize(a->ins); sqlite3_finalize(a->sel); sqlite3_finalize(a->cnt);
    if (a->db) sqlite3_close(a->db);
    free(a);
}

AccResult accounts_register(Accounts *a, const char *user, size_t ulen, const char *pass, size_t plen) {
    if (!lb_valid_username(user, ulen) || !lb_valid_password(pass, plen)) return ACC_BAD_INPUT;
    char hash[crypto_pwhash_STRBYTES];
    if (crypto_pwhash_str(hash, pass, plen, a->ops, a->mem) != 0) return ACC_ERROR;
    char name[LB_USER_MAX + 1];
    memcpy(name, user, ulen); name[ulen] = 0;
    sqlite3_reset(a->ins);
    sqlite3_bind_text(a->ins, 1, name, (int)ulen, SQLITE_STATIC);
    sqlite3_bind_text(a->ins, 2, hash, -1, SQLITE_STATIC);
    sqlite3_bind_int64(a->ins, 3, (sqlite3_int64)time(NULL));
    int rc = sqlite3_step(a->ins);
    sqlite3_reset(a->ins);
    sodium_memzero(hash, sizeof(hash));
    if (rc == SQLITE_DONE) return ACC_OK;
    return sqlite3_extended_errcode(a->db) == SQLITE_CONSTRAINT_UNIQUE ? ACC_TAKEN : ACC_ERROR;
}

AccResult accounts_login(Accounts *a, const char *user, size_t ulen, const char *pass, size_t plen,
                         uint32_t *user_id, char name[LB_USER_MAX + 1]) {
    if (!lb_valid_username(user, ulen) || !lb_valid_password(pass, plen)) return ACC_BAD_INPUT;
    char uname[LB_USER_MAX + 1];
    memcpy(uname, user, ulen); uname[ulen] = 0;
    sqlite3_reset(a->sel);
    sqlite3_bind_text(a->sel, 1, uname, (int)ulen, SQLITE_STATIC);
    int rc = sqlite3_step(a->sel);
    AccResult res;
    if (rc == SQLITE_ROW) {
        const char *hash = (const char *)sqlite3_column_text(a->sel, 2);
        if (hash && crypto_pwhash_str_verify(hash, pass, plen) == 0) {
            *user_id = (uint32_t)sqlite3_column_int64(a->sel, 0);
            snprintf(name, LB_USER_MAX + 1, "%s", (const char *)sqlite3_column_text(a->sel, 1));
            res = ACC_OK;
        } else res = ACC_AUTH_FAIL;
    } else if (rc == SQLITE_DONE) {
        volatile int burn = crypto_pwhash_str_verify(a->dummy_hash, pass, plen);   /* same cost as a real check */
        (void)burn;
        res = ACC_AUTH_FAIL;                                                        /* whatever the outcome: unknown user */
    } else res = ACC_ERROR;
    sqlite3_reset(a->sel);
    return res;
}

long accounts_count(Accounts *a) {
    sqlite3_reset(a->cnt);
    long n = sqlite3_step(a->cnt) == SQLITE_ROW ? (long)sqlite3_column_int64(a->cnt, 0) : -1;
    sqlite3_reset(a->cnt);
    return n;
}
