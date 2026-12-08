// render/theme.h — Tempo Drift palette and shared drawing helpers
//
// Everything on screen is drawn procedurally with raylib shapes; there are no
// image assets. The palette gives the game its identity: deep indigo
// background, cyan player, coral hazards, amber pads, violet portals.
#ifndef TD_THEME_H
#define TD_THEME_H

#include "raylib.h"

#define TD_COL(r, g, b) ((Color){ (r), (g), (b), 255 })

static const Color TD_BG        = {13, 16, 33, 255};    // deep indigo
static const Color TD_GRID      = {26, 33, 64, 255};
static const Color TD_GRID_DIM  = {20, 25, 48, 255};
static const Color TD_GRID_HI   = {86, 104, 172, 255};
static const Color TD_GROUND    = {16, 20, 42, 255};
static const Color TD_GROUND_HI = {56, 72, 128, 255};

static const Color TD_PLAYER    = {102, 240, 255, 255};  // cyan
static const Color TD_PLAYER_D  = {24, 108, 128, 255};
static const Color TD_BLOCK     = {38, 51, 94, 255};
static const Color TD_BLOCK_HI  = {127, 143, 217, 255};
static const Color TD_BLOCK_LO  = {30, 40, 74, 255};
static const Color TD_SPIKE     = {255, 84, 112, 255};  // coral hazard
static const Color TD_SPIKE_D   = {128, 32, 50, 255};
static const Color TD_PAD       = {255, 179, 0, 255};   // amber
static const Color TD_PORTAL     = {178, 107, 255, 255}; // violet
static const Color TD_CHECK     = {108, 247, 161, 255};  // green
static const Color TD_FINISH    = {255, 236, 170, 255};  // warm white
static const Color TD_TEXT      = {232, 236, 255, 255};
static const Color TD_TEXT_DIM  = {130, 140, 180, 255};
static const Color TD_ACCENT    = {102, 240, 255, 255};

// UI
static const Color TD_UI_BG     = {18, 22, 44, 230};
static const Color TD_UI_EDGE   = {66, 80, 140, 255};
static const Color TD_UI_HOVER  = {40, 52, 96, 255};

// Colors with alpha.
Color td_fade(Color c, float a);

// Panel with soft border and slight glow line at the top.
void td_draw_panel(Rectangle r);
// Rounded button; returns true on click. `hot` forces the highlighted look.
bool td_button(Rectangle r, const char *label, bool hot, bool *held_out);
// Simple vertical slider 0..1.
float td_slider_v(Rectangle r, float value);
// Draw text with a subtle shadow.
void td_text(const char *s, int x, int y, int size, Color c);
int td_text_width(const char *s, int size);

// Filled triangle (raylib has no filled triangle primitive).
void td_tri(Vector2 a, Vector2 b, Vector2 c, Color col);

#endif // TD_THEME_H
