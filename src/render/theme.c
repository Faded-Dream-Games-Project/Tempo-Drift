// render/theme.c — palette helpers and shared UI drawing
#include "render/theme.h"

#include <string.h>

Color td_fade(Color c, float a) {
    if (a < 0) a = 0;
    if (a > 1) a = 1;
    c.a = (unsigned char)(a * 255.0f);
    return c;
}

void td_tri(Vector2 a, Vector2 b, Vector2 c, Color col) {
    DrawTriangle(a, b, c, col);
}

void td_draw_panel(Rectangle r) {
    DrawRectangleRec(r, TD_UI_BG);
    DrawRectangleLinesEx(r, 1.0f, TD_UI_EDGE);
    DrawLine((int)r.x + 6, (int)r.y, (int)(r.x + r.width - 6), (int)r.y,
             td_fade(TD_ACCENT, 0.55f));
}

bool td_button(Rectangle r, const char *label, bool hot, bool *held_out) {
    Vector2 m = GetMousePosition();
    bool inside = CheckCollisionPointRec(m, r);
    bool pressed = inside && IsMouseButtonPressed(MOUSE_LEFT_BUTTON);
    bool held = inside && IsMouseButtonDown(MOUSE_LEFT_BUTTON);
    if (held_out) *held_out = held;
    Color fill = hot ? TD_UI_HOVER : TD_UI_BG;
    if (inside) fill = TD_UI_HOVER;
    DrawRectangleRec(r, fill);
    DrawRectangleLinesEx(r, 1.0f, hot ? TD_ACCENT : TD_UI_EDGE);
    int fs = 20;
    int tw = MeasureText(label, fs);
    Color col = inside ? TD_ACCENT : TD_TEXT;
    DrawText(label, (int)(r.x + r.width / 2 - tw / 2), (int)(r.y + r.height / 2 - fs / 2),
             fs, col);
    return pressed;
}

float td_slider_v(Rectangle r, float value) {
    Vector2 m = GetMousePosition();
    bool active = IsMouseButtonDown(MOUSE_LEFT_BUTTON) &&
                  CheckCollisionPointRec(m, r);
    if (active) {
        value = (m.y - r.y) / r.height;
        if (value < 0) value = 0;
        if (value > 1) value = 1;
    }
    DrawRectangleRec(r, TD_GRID_DIM);
    float fy = r.y + r.height * value;
    DrawRectangle((int)r.x, (int)fy - 3, (int)r.width, 6, TD_ACCENT);
    return value;
}

void td_text(const char *s, int x, int y, int size, Color c) {
    DrawText(s, x + 1, y + 1, size, td_fade(BLACK, 0.6f));
    DrawText(s, x, y, size, c);
}

int td_text_width(const char *s, int size) { return MeasureText(s, size); }
