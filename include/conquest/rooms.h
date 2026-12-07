#ifndef CONQUEST_ROOMS_H
#define CONQUEST_ROOMS_H
/* Room / team / ready rules. Pure data and logic: no sockets, no I/O, no ncurses. The lobby worker serialises
 * every command through this module (single-threaded poll loop), so two simultaneous JOINs are simply applied
 * one after the other and the second one fails with ROOM_FULL / TEAM_FULL: capacities can never be exceeded. */
#include <stdbool.h>
#include <stdint.h>
#include "conquest/lobby_proto.h"

typedef struct { LbMember mem; uint32_t session; } RoomMember;
typedef struct {
    bool used;
    uint32_t id, host_user, match_id;
    char name[LB_ROOM_NAME_MAX + 1];
    LbRoomPhase state;
    RoomMember m[LB_ROOM_CAP];                 /* join order: m[0] is the oldest member = next host */
    int n;
    int start_phase;                           /* lobby.c bookkeeping for the hand-off (0 = none) */
    int64_t deadline_ms;
} Room;

typedef struct { Room rooms[LB_MAX_ROOMS]; uint32_t next_id; int count; } Rooms;

typedef enum {
    RE_OK = 0, RE_NOT_FOUND, RE_FULL, RE_IN_GAME, RE_ALREADY_IN_ROOM, RE_NOT_IN_ROOM, RE_NOT_HOST, RE_TEAM_FULL,
    RE_BAD_TEAM, RE_NO_TEAM, RE_LIMIT, RE_BAD_STATE, RE_BAD_NAME,
    RE_START_TEAMS, RE_START_UNASSIGNED, RE_START_NOT_READY
} RoomErr;

void rooms_init(Rooms *r);
Room *rooms_find(Rooms *r, uint32_t room_id);
/* The room the user is in, and optionally the member index. */
Room *rooms_of_user(Rooms *r, uint32_t user_id, int *idx);

RoomErr rooms_create(Rooms *r, uint32_t user_id, uint32_t session, const char *user_name, const char *room_name, Room **out);
RoomErr rooms_join(Rooms *r, uint32_t room_id, uint32_t user_id, uint32_t session, const char *user_name, Room **out);
/* Removes the user from their room whatever its state. The room is deleted when it becomes empty (*deleted).
 * If the host left, the oldest remaining member becomes host (*new_host = that user id, else 0). */
RoomErr rooms_leave(Rooms *r, uint32_t user_id, Room **room, bool *deleted, uint32_t *new_host);
void rooms_delete(Rooms *r, Room *room);

RoomErr rooms_set_team(Rooms *r, uint32_t user_id, int team, Room **room);   /* choose or change; resets Ready */
RoomErr rooms_leave_team(Rooms *r, uint32_t user_id, Room **room);           /* resets Ready */
RoomErr rooms_set_ready(Rooms *r, uint32_t user_id, bool ready, Room **room);
RoomErr rooms_check_start(Rooms *r, uint32_t user_id, Room **room);         /* host only + start conditions */
void rooms_begin_start(Room *room);                                          /* WAITING -> STARTING */
void rooms_rollback_start(Room *room);                                       /* STARTING -> WAITING, everyone Not Ready */
void rooms_mark_in_game(Room *room, uint32_t match_id);                      /* STARTING -> IN_GAME */
bool rooms_remove_session(Room *room, uint32_t session);                     /* in-game member gone; true if found */

int rooms_team_count(const Room *room, int team);
/* Chỉ dành cho --dev-user: như rooms_check_start nhưng tự xếp người chưa có đội và coi mọi người đã Ready, không đòi đủ số đội. */
RoomErr rooms_force_start(Rooms *r, uint32_t user_id, Room **out);
void room_to_state(const Room *room, LbRoomState *out);
int rooms_list(Rooms *r, LbRoomInfo *out, int max);
const char *room_err_text(RoomErr e);
#endif
