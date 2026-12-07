#ifndef CONQUEST_LOBBY_CONFIG_H
#define CONQUEST_LOBBY_CONFIG_H
/* Single source of truth for Phase 3 (authentication, lobby, rooms, teams). Server, client and tests all
 * read these values; nothing here is a confirmed game rule unless REQUIREMENTS.md says so.
 *
 * TEMPORARY DEMO DECISIONS (not confirmed by REQUIREMENTS.md, see LOBBY_DESIGN.md):
 *   - LB_TEAMS = 3: the UI mock shows Team Red / Blue / Purple. Requirement 6 ("how many teams per match")
 *     is still open. Change it here only.
 *   - Start conditions: at least LB_MIN_TEAMS_TO_START teams occupied, every member picked a team and is
 *     Ready (host included). Teams need not be full: the brief only fixes the maximum of 3 per team. */

#define LB_TEAMS              3
#define LB_TEAM_SIZE          3                          /* given by the brief: at most 3 players per team */
#define LB_ROOM_CAP           (LB_TEAMS * LB_TEAM_SIZE)  /* players per room */
#define LB_MIN_TEAMS_TO_START 2
#define LB_MAX_ROOMS          64

/* Input limits (bytes). Usernames are ASCII so they are safe in logs and the database. */
#define LB_USER_MIN           3
#define LB_USER_MAX           20
#define LB_PASS_MIN           6
#define LB_PASS_MAX           64
#define LB_ROOM_NAME_MIN      1
#define LB_ROOM_NAME_MAX      32

/* Brute-force protection, per source IP (see lobby.c). Overridable at server start for tests. */
#define LB_AUTH_FAIL_LIMIT    5          /* failed logins inside the window => blocked */
#define LB_AUTH_WINDOW_MS     60000
#define LB_AUTH_BLOCK_MS      30000
#define LB_REGISTER_LIMIT     20         /* REGISTER attempts per window per IP */

/* Match start (lobby -> supervisor -> match worker hand-off). */
#define LB_MATCH_INIT_MS      3000       /* the supervisor waits this long for the new worker to report READY */
#define LB_HANDOFF_DRAIN_MS   3000       /* members must have an empty send queue by then or they are dropped */
#define LB_HANDOFF_ACK_MS     5000       /* match worker must confirm the adoption within this time */

/* Mock Battlefield bootstrap only: Phase 3 has no game engine, so every player starts at the UI mock's centre node.
 * Real spawn positions belong to the Phase 4 engine. */
#define LB_MOCK_SPAWN_X       32
#define LB_MOCK_SPAWN_Y       16
#define LB_MATCH_BOOT_MS      15000      /* a match worker that never receives its hand-off exits after this long */

#define LB_DEFAULT_DB         "data/conquest.db"

/* Argon2id cost (libsodium). "Interactive" is the library's recommendation for logins; tests use the minimum
 * through --pwhash-fast so that hundreds of registrations stay fast. Never use the fast setting for real data. */
#define LB_PW_FAST_OPS        1
#define LB_PW_FAST_MEM        8192

static inline const char *lb_team_name(int team) {
    static const char *const names[] = { "No team", "Team Red", "Team Blue", "Team Purple" };
    return team >= 0 && team <= LB_TEAMS && team < (int)(sizeof(names) / sizeof(names[0])) ? names[team] : "?";
}
#endif
