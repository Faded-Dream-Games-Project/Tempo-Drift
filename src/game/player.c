// game/player.c — vertical physics implementation
#include "game/player.h"

void td_player_reset(td_player *p, float x, float y) {
    p->x = x;
    p->y = y;
    p->vy = 0;
    p->grounded = true;
    p->holding = false;
    p->buffer = 0;
    p->coyote = 0;
    p->jumps = 0;
}

void td_player_press(td_player *p) { p->buffer = TD_JUMP_BUFFER; }

void td_player_release(td_player *p) {
    p->holding = false;
    // A release clears the buffer only if it was not from a held state:
    // holding is what keeps auto-jump going; a quick tap keeps its buffer.
}

bool td_player_wants_jump(const td_player *p) {
    return p->holding || p->buffer > 0;
}

void td_player_do_jump(td_player *p) {
    p->vy = -TD_JUMP_V;
    p->grounded = false;
    p->coyote = 0;
    p->buffer = 0;
    p->jumps++;
}

void td_player_vertical(td_player *p, double dt) {
    p->vy += (float)(TD_GRAVITY * dt);
    p->y += p->vy * (float)dt;
    if (p->buffer > 0) p->buffer -= (float)dt;
    if (p->coyote > 0) p->coyote -= (float)dt;
}
