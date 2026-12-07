/* Unit tests for account storage and password hashing (SQLite + libsodium Argon2id), and for the shared codecs.
 * The minimum Argon2id cost is used so the test stays fast; the code path is the same. */
#include "check.h"
#include "conquest/accounts.h"
#include "conquest/lobby_proto.h"
#include <sqlite3.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>

#define PW(s) (s), strlen(s)
static char dbpath[128];

static Accounts *open_db(void) {
    char err[160];
    Accounts *a = accounts_open(dbpath, LB_PW_FAST_OPS, LB_PW_FAST_MEM, err, sizeof(err));
    if (!a) printf("  open failed: %s\n", err);
    return a;
}

static void test_register_and_login(void) {
    Accounts *a = open_db();
    CHECK(a != NULL);
    if (!a) return;
    CHECK(accounts_register(a, PW("alice_01"), PW("correct horse")) == ACC_OK);
    CHECK(accounts_count(a) == 1);
    uint32_t id = 0; char name[LB_USER_MAX + 1];
    CHECK(accounts_login(a, PW("alice_01"), PW("correct horse"), &id, name) == ACC_OK && id > 0 && !strcmp(name, "alice_01"));
    CHECK(accounts_login(a, PW("alice_01"), PW("wrong password"), &id, name) == ACC_AUTH_FAIL);
    CHECK(accounts_login(a, PW("nobody"), PW("correct horse"), &id, name) == ACC_AUTH_FAIL);       /* unknown user = same result */
    CHECK(accounts_login(a, PW("ALICE_01"), PW("correct horse"), &id, name) == ACC_OK && !strcmp(name, "alice_01"));  /* case-insensitive */
    accounts_close(a);
}

static void test_duplicates_and_validation(void) {
    Accounts *a = open_db();
    if (!a) { CHECK(0); return; }
    CHECK(accounts_register(a, PW("alice_01"), PW("another pass")) == ACC_TAKEN);                  /* already stored by the previous test */
    CHECK(accounts_register(a, PW("ALICE_01"), PW("another pass")) == ACC_TAKEN);                  /* names are case-insensitive */
    CHECK(accounts_register(a, PW("ab"), PW("long enough")) == ACC_BAD_INPUT);                     /* too short */
    CHECK(accounts_register(a, PW("this_name_is_way_too_long"), PW("long enough")) == ACC_BAD_INPUT);
    CHECK(accounts_register(a, PW("bad name"), PW("long enough")) == ACC_BAD_INPUT);               /* space */
    CHECK(accounts_register(a, PW("bad;name"), PW("long enough")) == ACC_BAD_INPUT);
    CHECK(accounts_register(a, PW("x'); DROP TABLE users;--"), PW("long enough")) == ACC_BAD_INPUT);
    CHECK(accounts_register(a, PW("carol"), PW("short")) == ACC_BAD_INPUT);                        /* password < 6 */
    char longpw[LB_PASS_MAX + 2];
    memset(longpw, 'p', sizeof(longpw) - 1); longpw[sizeof(longpw) - 1] = 0;
    CHECK(accounts_register(a, PW("carol"), longpw, strlen(longpw)) == ACC_BAD_INPUT);             /* password > 64 */
    CHECK(accounts_register(a, PW("carol"), "ctrl\tchar", 9) == ACC_BAD_INPUT);
    CHECK(accounts_count(a) == 1);                                                                 /* nothing rejected was stored */
    uint32_t id; char name[LB_USER_MAX + 1];
    /* SQL injection attempts are just wrong names/passwords, and the table survives */
    CHECK(accounts_login(a, PW("alice_01' OR '1'='1"), PW("whatever1"), &id, name) == ACC_BAD_INPUT);
    CHECK(accounts_login(a, PW("alice_01"), PW("' OR '1'='1"), &id, name) == ACC_AUTH_FAIL);
    CHECK(accounts_count(a) == 1);
    accounts_close(a);
}

static void test_passwords_are_not_stored(void) {
    sqlite3 *db = NULL;
    CHECK(sqlite3_open_v2(dbpath, &db, SQLITE_OPEN_READONLY, NULL) == SQLITE_OK);
    sqlite3_stmt *st = NULL;
    CHECK(sqlite3_prepare_v2(db, "SELECT pwhash FROM users", -1, &st, NULL) == SQLITE_OK);
    int rows = 0;
    while (sqlite3_step(st) == SQLITE_ROW) {
        const char *h = (const char *)sqlite3_column_text(st, 0);
        rows++;
        CHECK(h && strncmp(h, "$argon2id$", 10) == 0);                                            /* Argon2id PHC string */
        CHECK(h && !strstr(h, "correct horse"));
    }
    CHECK(rows == 1);
    sqlite3_finalize(st);
    sqlite3_close(db);
}

static void test_persistence(void) {
    Accounts *a = open_db();                                                                       /* reopened: data survived */
    if (!a) { CHECK(0); return; }
    uint32_t id; char name[LB_USER_MAX + 1];
    CHECK(accounts_count(a) == 1 && accounts_login(a, PW("alice_01"), PW("correct horse"), &id, name) == ACC_OK);
    accounts_close(a);
}

static void test_codecs(void) {
    uint8_t b[256];
    char u[LB_USER_MAX + 1], p[LB_PASS_MAX + 1];
    size_t ul, pl;
    size_t n = lb_pack_credentials(b, sizeof(b), "alice_01", "secret pw");
    CHECK(n == 2 + 8 + 9 && lb_unpack_credentials(b, n, u, p, &ul, &pl) && !strcmp(u, "alice_01") && !strcmp(p, "secret pw"));
    CHECK(!lb_unpack_credentials(b, n - 1, u, p, &ul, &pl));                                       /* truncated */
    uint8_t extra[300]; memcpy(extra, b, n); extra[n] = 7;
    CHECK(!lb_unpack_credentials(extra, n + 1, u, p, &ul, &pl));                                   /* trailing garbage */
    uint8_t liar[8] = { 200, 'a', 'b', 0, 0, 0, 0, 0 };
    CHECK(!lb_unpack_credentials(liar, sizeof(liar), u, p, &ul, &pl));                             /* length beyond the data */
    CHECK(lb_pack_credentials(b, 5, "alice_01", "secret pw") == 0);                                /* output too small */
    CHECK(lb_valid_room_name("Castle 1", 8) && !lb_valid_room_name("a\nb", 3) && !lb_valid_room_name("", 0));
    LbBootstrap bo = { 7, 2, { { 1, 1, 32, 16, "a" }, { 2, 2, 32, 16, "b" } } }, back;
    n = lb_pack_bootstrap(b, sizeof(b), &bo);
    CHECK(n && lb_unpack_bootstrap(b, n, &back) && back.n == 2 && back.p[1].team == 2 && !strcmp(back.p[0].name, "a"));
    LbMatchStarted ms = { 7, 3, 1234, 9, 2, "carol" }, mb;
    n = lb_pack_match_started(b, sizeof(b), &ms);
    CHECK(n && lb_unpack_match_started(b, n, &mb) && mb.match_id == 7 && mb.room_id == 3 && mb.team == 2 && !strcmp(mb.username, "carol"));
}

int main(int argc, char **argv) {
    if (argc > 1) g_filter = argv[1];
    snprintf(dbpath, sizeof(dbpath), "build/test-accounts-%d.db", (int)getpid());
    unlink(dbpath);
    RUN(test_register_and_login);
    RUN(test_duplicates_and_validation);
    RUN(test_passwords_are_not_stored);
    RUN(test_persistence);
    RUN(test_codecs);
    unlink(dbpath);
    TEST_END();
}
