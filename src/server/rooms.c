#include "conquest/rooms.h"
#include <stdio.h>
#include <string.h>

void rooms_init(Rooms *r) { memset(r, 0, sizeof(*r)); r->next_id = 1; }

Room *rooms_find(Rooms *r, uint32_t id) {
    for (int i = 0; i < LB_MAX_ROOMS; i++) if (r->rooms[i].used && r->rooms[i].id == id) return &r->rooms[i];
    return NULL;
}

Room *rooms_of_user(Rooms *r, uint32_t user_id, int *idx) {
    for (int i = 0; i < LB_MAX_ROOMS; i++) {
        Room *room = &r->rooms[i];
        if (!room->used) continue;
        for (int k = 0; k < room->n; k++) if (room->m[k].mem.user_id == user_id) { if (idx) *idx = k; return room; }
    }
    return NULL;
}

static void add_member(Room *room, uint32_t user_id, uint32_t session, const char *name) {
    RoomMember *m = &room->m[room->n++];
    memset(m, 0, sizeof(*m));
    m->mem.user_id = user_id;
    snprintf(m->mem.name, sizeof(m->mem.name), "%s", name);
    m->session = session;
}

RoomErr rooms_create(Rooms *r, uint32_t user_id, uint32_t session, const char *user_name, const char *room_name, Room **out) {
    if (!lb_valid_room_name(room_name, strlen(room_name))) return RE_BAD_NAME;
    if (rooms_of_user(r, user_id, NULL)) return RE_ALREADY_IN_ROOM;
    Room *slot = NULL;
    for (int i = 0; i < LB_MAX_ROOMS; i++) if (!r->rooms[i].used) { slot = &r->rooms[i]; break; }
    if (!slot) return RE_LIMIT;
    memset(slot, 0, sizeof(*slot));
    slot->used = true;
    slot->id = r->next_id++;                    /* monotonic: an id is never reused while the server runs */
    snprintf(slot->name, sizeof(slot->name), "%s", room_name);
    slot->host_user = user_id;
    slot->state = LB_ROOM_WAITING;
    add_member(slot, user_id, session, user_name);
    r->count++;
    if (out) *out = slot;
    return RE_OK;
}

RoomErr rooms_join(Rooms *r, uint32_t room_id, uint32_t user_id, uint32_t session, const char *user_name, Room **out) {
    if (rooms_of_user(r, user_id, NULL)) return RE_ALREADY_IN_ROOM;
    Room *room = rooms_find(r, room_id);
    if (!room) return RE_NOT_FOUND;
    if (room->state != LB_ROOM_WAITING) return RE_IN_GAME;
    if (room->n >= LB_ROOM_CAP) return RE_FULL;
    add_member(room, user_id, session, user_name);
    if (out) *out = room;
    return RE_OK;
}

void rooms_delete(Rooms *r, Room *room) { if (room->used) { memset(room, 0, sizeof(*room)); r->count--; } }

static void remove_at(Room *room, int k) {
    memmove(&room->m[k], &room->m[k + 1], (size_t)(room->n - k - 1) * sizeof(room->m[0]));
    room->n--;
    memset(&room->m[room->n], 0, sizeof(room->m[0]));
}

RoomErr rooms_leave(Rooms *r, uint32_t user_id, Room **out, bool *deleted, uint32_t *new_host) {
    int k;
    Room *room = rooms_of_user(r, user_id, &k);
    if (deleted) *deleted = false;
    if (new_host) *new_host = 0;
    if (!room) return RE_NOT_IN_ROOM;
    remove_at(room, k);
    if (room->n == 0) { rooms_delete(r, room); if (deleted) *deleted = true; room = NULL; }
    else if (room->host_user == user_id) { room->host_user = room->m[0].mem.user_id; if (new_host) *new_host = room->host_user; }
    if (out) *out = room;
    return RE_OK;
}

bool rooms_remove_session(Room *room, uint32_t session) {
    for (int k = 0; k < room->n; k++) if (room->m[k].session == session) {
        uint32_t uid = room->m[k].mem.user_id;
        remove_at(room, k);
        if (room->n && room->host_user == uid) room->host_user = room->m[0].mem.user_id;
        return true;
    }
    return false;
}

int rooms_team_count(const Room *room, int team) {
    int c = 0;
    for (int i = 0; i < room->n; i++) if (room->m[i].mem.team == team) c++;
    return c;
}

/* Common prologue of the "change my own membership" commands. */
static RoomErr member_in_waiting_room(Rooms *r, uint32_t user_id, Room **room, int *idx) {
    *room = rooms_of_user(r, user_id, idx);
    if (!*room) return RE_NOT_IN_ROOM;
    if ((*room)->state != LB_ROOM_WAITING) return RE_BAD_STATE;     /* no team changes once the match starts */
    return RE_OK;
}

RoomErr rooms_set_team(Rooms *r, uint32_t user_id, int team, Room **out) {
    Room *room; int k;
    RoomErr e = member_in_waiting_room(r, user_id, &room, &k);
    if (e) return e;
    if (team < 1 || team > LB_TEAMS) return RE_BAD_TEAM;
    if (room->m[k].mem.team == team) { if (out) *out = room; return RE_OK; }      /* already there: nothing changes */
    if (rooms_team_count(room, team) >= LB_TEAM_SIZE) return RE_TEAM_FULL;
    room->m[k].mem.team = (uint8_t)team;
    room->m[k].mem.ready = 0;                                                      /* changing team resets Ready */
    if (out) *out = room;
    return RE_OK;
}

RoomErr rooms_leave_team(Rooms *r, uint32_t user_id, Room **out) {
    Room *room; int k;
    RoomErr e = member_in_waiting_room(r, user_id, &room, &k);
    if (e) return e;
    room->m[k].mem.team = 0;
    room->m[k].mem.ready = 0;
    if (out) *out = room;
    return RE_OK;
}

RoomErr rooms_set_ready(Rooms *r, uint32_t user_id, bool ready, Room **out) {
    Room *room; int k;
    RoomErr e = member_in_waiting_room(r, user_id, &room, &k);
    if (e) return e;
    if (ready && room->m[k].mem.team == 0) return RE_NO_TEAM;
    room->m[k].mem.ready = ready ? 1 : 0;
    if (out) *out = room;
    return RE_OK;
}

RoomErr rooms_check_start(Rooms *r, uint32_t user_id, Room **out) {
    Room *room = rooms_of_user(r, user_id, NULL);
    if (!room) return RE_NOT_IN_ROOM;
    if (room->host_user != user_id) return RE_NOT_HOST;
    if (room->state != LB_ROOM_WAITING) return RE_BAD_STATE;                       /* Start Match works exactly once */
    int teams = 0;
    for (int t = 1; t <= LB_TEAMS; t++) if (rooms_team_count(room, t) > 0) teams++;
    for (int i = 0; i < room->n; i++) if (room->m[i].mem.team == 0) return RE_START_UNASSIGNED;
    if (teams < LB_MIN_TEAMS_TO_START) return RE_START_TEAMS;
    for (int i = 0; i < room->n; i++) if (!room->m[i].mem.ready) return RE_START_NOT_READY;
    if (out) *out = room;
    return RE_OK;
}

RoomErr rooms_force_start(Rooms *r, uint32_t user_id, Room **out) {
    Room *room = rooms_of_user(r, user_id, NULL);
    if (!room) return RE_NOT_IN_ROOM;
    if (room->host_user != user_id) return RE_NOT_HOST;
    if (room->state != LB_ROOM_WAITING) return RE_BAD_STATE;
    for (int i = 0; i < room->n; i++) {
        if (room->m[i].mem.team == 0) {
            for (int t = 1; t <= LB_TEAMS; t++) if (rooms_team_count(room, t) < LB_TEAM_SIZE) { room->m[i].mem.team = (uint8_t)t; break; }
            if (room->m[i].mem.team == 0) return RE_START_UNASSIGNED;
        }
        room->m[i].mem.ready = 1;
    }
    if (out) *out = room;
    return RE_OK;
}

void rooms_begin_start(Room *room) { room->state = LB_ROOM_STARTING; }
void rooms_rollback_start(Room *room) {
    room->state = LB_ROOM_WAITING;
    room->match_id = 0;
    room->start_phase = 0;
    for (int i = 0; i < room->n; i++) room->m[i].mem.ready = 0;
}
void rooms_mark_in_game(Room *room, uint32_t match_id) { room->state = LB_ROOM_IN_GAME; room->match_id = match_id; }

void room_to_state(const Room *room, LbRoomState *s) {
    memset(s, 0, sizeof(*s));
    s->id = room->id; s->state = (uint8_t)room->state; s->cap = LB_ROOM_CAP;
    s->host_user = room->host_user; s->match_id = room->match_id; s->n = (uint8_t)room->n;
    snprintf(s->name, sizeof(s->name), "%s", room->name);
    for (int i = 0; i < room->n; i++) s->m[i] = room->m[i].mem;
}

int rooms_list(Rooms *r, LbRoomInfo *out, int max) {
    int c = 0;
    for (int i = 0; i < LB_MAX_ROOMS && c < max; i++) {
        const Room *room = &r->rooms[i];
        if (!room->used) continue;
        LbRoomInfo *o = &out[c++];
        memset(o, 0, sizeof(*o));
        o->id = room->id; o->state = (uint8_t)room->state; o->players = (uint8_t)room->n; o->cap = LB_ROOM_CAP;
        snprintf(o->name, sizeof(o->name), "%s", room->name);
        for (int k = 0; k < room->n; k++) if (room->m[k].mem.user_id == room->host_user) snprintf(o->host, sizeof(o->host), "%s", room->m[k].mem.name);
    }
    return c;
}

const char *room_err_text(RoomErr e) {
    switch (e) {
    case RE_OK: return "ok";
    case RE_NOT_FOUND: return "room does not exist";
    case RE_FULL: return "room is full";
    case RE_IN_GAME: return "room is not accepting players (match in progress)";
    case RE_ALREADY_IN_ROOM: return "already in a room";
    case RE_NOT_IN_ROOM: return "not in a room";
    case RE_NOT_HOST: return "only the host can do that";
    case RE_TEAM_FULL: return "that team is full";
    case RE_BAD_TEAM: return "invalid team";
    case RE_NO_TEAM: return "choose a team first";
    case RE_LIMIT: return "too many rooms on the server";
    case RE_BAD_STATE: return "not allowed while the match is starting or running";
    case RE_BAD_NAME: return "invalid room name";
    case RE_START_TEAMS: return "at least two teams need players";
    case RE_START_UNASSIGNED: return "every player must choose a team";
    case RE_START_NOT_READY: return "every player must be Ready";
    }
    return "?";
}
