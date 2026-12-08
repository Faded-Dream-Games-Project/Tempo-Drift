// game/player.h — vertical physics state machine (pure logic, no rendering)
//
// Coordinate convention: +y points DOWN. The floor surface is y = 0, so
// "above the floor" is negative y, and falling into a pit goes positive.
// The player never controls horizontal speed; the world moves it.
#ifndef TD_PLAYER_PHYS_H
#define TD_PLAYER_PHYS_H

#include "core/td.h"

typedef struct {
    float x, y;      // center-x, feet-y (world units)
    float vy;        // vertical velocity (+ = down)
    bool grounded;
    bool holding;   // jump input currently held
    float buffer;    // seconds left on a buffered jump press
    float coyote;   // seconds left of coyote time after leaving ground
    int jumps;       // stat: jumps performed
} td_player;

void td_player_reset(td_player *p, float x, float y);
void td_player_press(td_player *p);    // jump input edge
void td_player_release(td_player *p); // jump input released

// True when the player should jump right now (held or buffered).
bool td_player_wants_jump(const td_player *p);

// Jump impulse; consumes the buffer (holding keeps auto-jumping on landing).
void td_player_do_jump(td_player *p);

// Applies gravity and integrates y for one fixed step; decays timers.
// The caller resolves collisions afterwards (may set grounded, y, vy).
void td_player_vertical(td_player *p, double dt);

#endif // TD_PLAYER_PHYS_H
