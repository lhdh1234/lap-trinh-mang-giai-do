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

/* Nickname (guest session): nguồn cấu hình duy nhất. Độ dài tính theo ký tự Unicode (code point), mọi buffer theo byte.
 * Tên chỉ gồm ký tự BMP (tối đa 3 byte UTF-8/ký tự) nên LB_NAME_MAX_CHARS * 3 = LB_USER_MAX byte. */
#define LB_NAME_MIN_CHARS     3
#define LB_NAME_MAX_CHARS     20
#define LB_USER_MAX           60
#define LB_ROOM_NAME_MIN      1
#define LB_ROOM_NAME_MAX      32

/* Giới hạn tốc độ tạo guest session theo IP nguồn (kể cả lần xin tên bị từ chối). Có thể ghi đè khi khởi động server (--join-limit). */
#define LB_JOIN_LIMIT         40         /* số yêu cầu GUEST_JOIN mỗi cửa sổ mỗi IP */
#define LB_JOIN_WINDOW_MS     60000

/* Match start (lobby -> supervisor -> match worker hand-off). */
#define LB_MATCH_INIT_MS      3000       /* the supervisor waits this long for the new worker to report READY */
#define LB_HANDOFF_DRAIN_MS   3000       /* members must have an empty send queue by then or they are dropped */
#define LB_HANDOFF_ACK_MS     5000       /* match worker must confirm the adoption within this time */

/* Mock Battlefield bootstrap only: Phase 3 has no game engine, so every player starts at the UI mock's centre node.
 * Real spawn positions belong to the Phase 4 engine. */
#define LB_MOCK_SPAWN_X       32
#define LB_MOCK_SPAWN_Y       16
#define LB_MATCH_BOOT_MS      15000      /* a match worker that never receives its hand-off exits after this long */

static inline const char *lb_team_name(int team) {
    static const char *const names[] = { "No team", "Team Red", "Team Blue", "Team Purple" };
    return team >= 0 && team <= LB_TEAMS && team < (int)(sizeof(names) / sizeof(names[0])) ? names[team] : "?";
}
#endif
