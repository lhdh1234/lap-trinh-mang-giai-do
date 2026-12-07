#ifndef CONQUEST_ACCOUNTS_H
#define CONQUEST_ACCOUNTS_H
/* Account storage: SQLite (prepared statements only) + Argon2id password hashes (libsodium).
 * No network or room knowledge here. Passwords exist only as function arguments; they are never stored,
 * logged or returned. NOTE: the TCP protocol itself is not encrypted (no TLS in this project phase), so a
 * password is protected at rest but travels in clear text: use localhost / a controlled LAN with test accounts. */
#include <stddef.h>
#include <stdint.h>
#include "conquest/lobby_config.h"

typedef struct Accounts Accounts;
typedef enum { ACC_OK = 0, ACC_BAD_INPUT, ACC_TAKEN, ACC_AUTH_FAIL, ACC_ERROR } AccResult;

/* Opens (and creates) the database file and its parent directory. ops/mem are the Argon2id cost
 * (0 = libsodium "interactive"). Returns NULL and fills err on failure. */
Accounts *accounts_open(const char *path, unsigned long long ops, size_t mem, char *err, size_t errcap);
void accounts_close(Accounts *a);

AccResult accounts_register(Accounts *a, const char *user, size_t ulen, const char *pass, size_t plen);
/* On ACC_OK fills the account id and the name exactly as registered. Unknown user and wrong password
 * both return ACC_AUTH_FAIL (and cost one hash verification each, so timing does not reveal which). */
AccResult accounts_login(Accounts *a, const char *user, size_t ulen, const char *pass, size_t plen,
                         uint32_t *user_id, char name[LB_USER_MAX + 1]);
long accounts_count(Accounts *a);
#endif
