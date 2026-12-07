/* Unit tests for the room/team/ready rules (src/server/rooms.c): no sockets involved. */
#include "check.h"
#include "conquest/rooms.h"
#include <stdio.h>

static Rooms R;
static void fresh(void) { rooms_init(&R); }
static Room *mk(uint32_t host, const char *name) { Room *r = NULL; rooms_create(&R, host, host * 10, "host", name, &r); return r; }
static RoomErr join(uint32_t room, uint32_t user) { char n[16]; snprintf(n, sizeof(n), "u%u", user); return rooms_join(&R, room, user, user * 10, n, NULL); }

static void test_create_join_leave(void) {
    fresh();
    Room *a = NULL, *b = NULL;
    CHECK(rooms_create(&R, 1, 10, "alice", "Castle", &a) == RE_OK && a && a->host_user == 1 && a->n == 1);
    CHECK(rooms_create(&R, 2, 20, "bob", "Hill", &b) == RE_OK && b->id != a->id);                 /* unique ids */
    CHECK(rooms_create(&R, 1, 10, "alice", "Another", NULL) == RE_ALREADY_IN_ROOM);               /* one room per user */
    CHECK(rooms_create(&R, 3, 30, "carol", "", NULL) == RE_BAD_NAME);
    CHECK(rooms_create(&R, 3, 30, "carol", "   ", NULL) == RE_BAD_NAME);
    CHECK(join(999, 3) == RE_NOT_FOUND);
    CHECK(join(a->id, 3) == RE_OK && a->n == 2);
    CHECK(join(b->id, 3) == RE_ALREADY_IN_ROOM && b->n == 1);                                      /* not in two rooms at once */
    Room *left = NULL; bool deleted; uint32_t nh;
    CHECK(rooms_leave(&R, 3, &left, &deleted, &nh) == RE_OK && !deleted && left == a && a->n == 1);
    CHECK(rooms_leave(&R, 3, &left, &deleted, &nh) == RE_NOT_IN_ROOM);
    CHECK(rooms_leave(&R, 2, &left, &deleted, &nh) == RE_OK && deleted && left == NULL && R.count == 1);  /* empty room removed */
    CHECK(rooms_find(&R, b->id) == NULL || !rooms_find(&R, b->id)->used);
}

static void test_capacity_and_state(void) {
    fresh();
    Room *r = mk(1, "Full");
    for (uint32_t u = 2; u <= LB_ROOM_CAP; u++) CHECK(join(r->id, u) == RE_OK);
    CHECK(r->n == LB_ROOM_CAP);
    CHECK(join(r->id, 100) == RE_FULL);                                                            /* never above capacity */
    CHECK(r->n == LB_ROOM_CAP);
    Room *w = mk(200, "Other");
    rooms_begin_start(w);
    CHECK(join(w->id, 201) == RE_IN_GAME);                                                         /* no joining a started match */
}

static void test_room_limit(void) {
    fresh();
    for (uint32_t u = 1; u <= LB_MAX_ROOMS; u++) CHECK(mk(u, "r") != NULL);
    CHECK(rooms_create(&R, 9999, 1, "x", "overflow", NULL) == RE_LIMIT);
}

static void test_host_migration(void) {
    fresh();
    Room *r = mk(1, "Host");
    join(r->id, 2); join(r->id, 3);
    Room *left; bool deleted; uint32_t nh = 0;
    CHECK(rooms_leave(&R, 1, &left, &deleted, &nh) == RE_OK && nh == 2 && r->host_user == 2);     /* oldest remaining member */
    CHECK(rooms_leave(&R, 3, &left, &deleted, &nh) == RE_OK && nh == 0 && r->host_user == 2);     /* a non-host leaving changes nothing */
}

static void test_teams(void) {
    fresh();
    Room *r = mk(1, "Teams");
    for (uint32_t u = 2; u <= 7; u++) join(r->id, u);
    for (uint32_t u = 1; u <= 3; u++) CHECK(rooms_set_team(&R, u, 1, NULL) == RE_OK);
    CHECK(rooms_team_count(r, 1) == LB_TEAM_SIZE);
    CHECK(rooms_set_team(&R, 4, 1, NULL) == RE_TEAM_FULL);                                         /* 4th player refused */
    CHECK(rooms_team_count(r, 1) == 3);
    CHECK(rooms_set_team(&R, 4, 0, NULL) == RE_BAD_TEAM);
    CHECK(rooms_set_team(&R, 4, LB_TEAMS + 1, NULL) == RE_BAD_TEAM);
    CHECK(rooms_set_team(&R, 4, 2, NULL) == RE_OK);
    CHECK(rooms_set_team(&R, 1, 1, NULL) == RE_OK);                                                /* same team again: no-op */
    CHECK(rooms_set_ready(&R, 1, true, NULL) == RE_OK && r->m[0].mem.ready);
    CHECK(rooms_set_team(&R, 1, 1, NULL) == RE_OK && r->m[0].mem.ready);                           /* unchanged team keeps Ready */
    CHECK(rooms_set_team(&R, 1, 3, NULL) == RE_OK && !r->m[0].mem.ready);                          /* change resets Ready */
    CHECK(rooms_team_count(r, 1) == 2 && rooms_team_count(r, 3) == 1);                             /* slot freed at once */
    CHECK(rooms_set_team(&R, 5, 1, NULL) == RE_OK && rooms_team_count(r, 1) == 3);                 /* ...and can be taken */
    CHECK(rooms_leave_team(&R, 5, NULL) == RE_OK && rooms_team_count(r, 1) == 2);
    CHECK(rooms_set_ready(&R, 5, true, NULL) == RE_NO_TEAM);                                       /* Ready needs a team */
    CHECK(rooms_set_team(&R, 99, 1, NULL) == RE_NOT_IN_ROOM);
    Room *left; bool d; uint32_t nh;
    CHECK(rooms_leave(&R, 2, &left, &d, &nh) == RE_OK && rooms_team_count(r, 1) == 1);             /* leaving the room frees the slot */
}

static void test_start_conditions(void) {
    fresh();
    Room *r = mk(1, "Start");
    join(r->id, 2); join(r->id, 3);
    CHECK(rooms_check_start(&R, 2, NULL) == RE_NOT_HOST);
    CHECK(rooms_check_start(&R, 77, NULL) == RE_NOT_IN_ROOM);
    CHECK(rooms_check_start(&R, 1, NULL) == RE_START_UNASSIGNED);
    rooms_set_team(&R, 1, 1, NULL); rooms_set_team(&R, 2, 1, NULL); rooms_set_team(&R, 3, 1, NULL);
    CHECK(rooms_check_start(&R, 1, NULL) == RE_START_TEAMS);                                       /* one team is not enough */
    rooms_set_team(&R, 3, 2, NULL);
    CHECK(rooms_check_start(&R, 1, NULL) == RE_START_NOT_READY);
    rooms_set_ready(&R, 1, true, NULL); rooms_set_ready(&R, 2, true, NULL);
    CHECK(rooms_check_start(&R, 1, NULL) == RE_START_NOT_READY);                                   /* all members, 3 is not ready */
    rooms_set_ready(&R, 3, true, NULL);
    CHECK(rooms_check_start(&R, 1, NULL) == RE_OK);                                                /* teams of 2 and 1: not full is fine */
    rooms_set_ready(&R, 3, false, NULL);
    CHECK(rooms_check_start(&R, 1, NULL) == RE_START_NOT_READY);
    rooms_set_ready(&R, 3, true, NULL);
    rooms_begin_start(r);
    CHECK(rooms_check_start(&R, 1, NULL) == RE_BAD_STATE);                                         /* start works only once */
    CHECK(rooms_set_team(&R, 2, 2, NULL) == RE_BAD_STATE);                                         /* no team change after start */
    CHECK(rooms_leave_team(&R, 2, NULL) == RE_BAD_STATE);
    CHECK(rooms_set_ready(&R, 2, false, NULL) == RE_BAD_STATE);
    rooms_rollback_start(r);
    CHECK(r->state == LB_ROOM_WAITING && !r->m[0].mem.ready && !r->m[1].mem.ready && !r->m[2].mem.ready);
    CHECK(rooms_check_start(&R, 1, NULL) == RE_START_NOT_READY);                                   /* rollback needs fresh Ready */
    rooms_begin_start(r);
    rooms_mark_in_game(r, 5);
    CHECK(r->state == LB_ROOM_IN_GAME && r->match_id == 5);
    CHECK(rooms_remove_session(r, 20) && r->n == 2);                                               /* session of user 2 */
    CHECK(!rooms_remove_session(r, 12345));
}

static void test_snapshots(void) {
    fresh();
    Room *r = mk(1, "Snap");
    join(r->id, 2);
    rooms_set_team(&R, 2, 3, NULL);
    LbRoomState st;
    room_to_state(r, &st);
    CHECK(st.n == 2 && st.host_user == 1 && st.cap == LB_ROOM_CAP && st.m[1].team == 3);
    uint8_t buf[512];
    size_t n = lb_pack_room_state(buf, sizeof(buf), &st);
    LbRoomState back;
    CHECK(n > 0 && lb_unpack_room_state(buf, n, &back) && back.n == 2 && !strcmp(back.m[1].name, "u2") && back.m[1].team == 3);
    LbRoomInfo info[4];
    CHECK(rooms_list(&R, info, 4) == 1 && info[0].players == 2 && !strcmp(info[0].host, "host") && !strcmp(info[0].name, "Snap"));
}

int main(int argc, char **argv) {
    if (argc > 1) g_filter = argv[1];
    RUN(test_create_join_leave);
    RUN(test_capacity_and_state);
    RUN(test_room_limit);
    RUN(test_host_migration);
    RUN(test_teams);
    RUN(test_start_conditions);
    RUN(test_snapshots);
    TEST_END();
}
