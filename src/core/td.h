// core/td.h — shared basics for Tempo Drift
#ifndef TD_CORE_H
#define TD_CORE_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define TD_NAME "Tempo Drift"
#define TD_VERSION "1.0.0"

// Fixed simulation timestep (240 Hz).
#define TD_DT (1.0 / 240.0)

// World scale: one tile is 48 world units (pixels at zoom 1).
#define TD_TILE 48.0f

// Physics constants (world units, seconds).
#define TD_GRAVITY 2600.0f
#define TD_JUMP_V 870.0f
#define TD_BASE_SPEED 300.0f // horizontal speed at multiplier 1.0

// Player box (world units).
#define TD_PLAYER_W 34.0f
#define TD_PLAYER_H 34.0f

// Input timings.
#define TD_JUMP_BUFFER 0.09f  // seconds a jump press stays buffered
#define TD_COYOTE 0.06f       // seconds of coyote time after leaving ground

// Level limits enforced by the validator.
#define TD_LEVEL_MAX_OBJECTS 20000
#define TD_LEVEL_MAX_SPEEDS 64
#define TD_LEVEL_MAX_COLORS 64
#define TD_LEVEL_MAX_FILE_BYTES (8u * 1024u * 1024u)

#endif // TD_CORE_H
