// tests/test_physics.c — player + world simulation
#include "game/world.h"
#include "test_framework.h"

#include <stdlib.h>
#include <string.h>

// Runs a world for `seconds` at the fixed step, returning the events of the
// last step (accumulated in *all_ev).
static td_world *make_world(const char *objects_json) {
    static char err[256];
    char json[4096];
    snprintf(json, sizeof json,
             "{\"version\":1,\"meta\":{\"name\":\"t\"},\"objects\":[%s]}",
             objects_json ? objects_json : "");
    td_level *lvl = td_level_parse(json, err, sizeof err);
    if (!lvl) {
        printf("  (world build failed: %s)\n", err);
        return NULL;
    }
    td_world *w = calloc(1, sizeof *w);
    if (!w || !td_world_init(w, lvl)) {
        td_level_free(lvl);
        free(w);
        return NULL;
    }
    td_level_free(lvl); // world keeps its own copy
    return w;
}

static void run(td_world *w, double seconds, bool hold, unsigned *all_ev) {
    int steps = (int)(seconds / TD_DT + 0.5);
    for (int i = 0; i < steps; i++) {
        unsigned ev = td_world_step(w, TD_DT, hold);
        if (all_ev) *all_ev |= ev;
        if (w->dead || w->finished) break;
    }
}

static int gravity_and_fall(void) {
    td_world *w = make_world(""); // empty flat level
    TD_CHECK(w);
    // falling from a start height: put the player in the air
    w->player.y = -500;
    w->player.grounded = false;
    run(w, 1.0, false, NULL);
    // after 1 s of gravity (semi-implicit euler, dt=1/240) the player is on
    // the floor and grounded
    TD_CHECK(w->player.grounded);
    TD_CHECK_NEAR(w->player.y, 0.0, 0.01);
    // distance travelled horizontally: base speed 300 px/s
    TD_CHECK_NEAR(w->player.x, 300.0, 2.0);
    td_world_free(w);
    return 0;
}

static int jump_height(void) {
    td_world *w = make_world("");
    TD_CHECK(w);
    // peak height ~ v^2/(2g) = 870^2/5200 = 145.4 px
    float peak = 0;
    w->player.grounded = true;
    td_player_do_jump(&w->player);
    for (int i = 0; i < 240; i++) {
        td_world_step(w, TD_DT, false);
        if (w->player.y < peak) peak = w->player.y;
    }
    TD_CHECK_NEAR(peak, -870.0 * 870.0 / (2 * TD_GRAVITY), 3.0);
    // landed again by ~0.67 s
    TD_CHECK(w->player.grounded);
    td_world_free(w);
    return 0;
}

static int spike_death_and_jump_over(void) {
    // spike at x=30; player must die before x=32 without jumping
    {
        td_world *w = make_world("{\"type\":\"spike\",\"x\":30,\"y\":0}");
        TD_CHECK(w);
        unsigned ev = 0;
        run(w, 10, false, &ev);
        TD_CHECK(w->dead && w->death_kind == TD_DEATH_SPIKE);
        TD_CHECK(ev & TD_EV_DEATH);
        TD_CHECK(w->player.x < 32 * TD_TILE);
        td_world_free(w);
    }
    // holding jump auto-jumps over the spike
    {
        td_world *w = make_world("{\"type\":\"spike\",\"x\":30,\"y\":0}");
        TD_CHECK(w);
        run(w, 10, true, NULL);
        TD_CHECK(!w->dead);
        TD_CHECK(w->player.x > 33 * TD_TILE);
        td_world_free(w);
    }
    return 0;
}

static int wall_crash(void) {
    // a 3-high block wall: cannot be jumped over from the ground (3 tiles high)
    td_world *w = make_world("{\"type\":\"block\",\"x\":30,\"y\":0,\"props\":{\"w\":2,\"h\":3}}");
    TD_CHECK(w);
    run(w, 10, true, NULL);
    TD_CHECK(w->dead && w->death_kind == TD_DEATH_CRASH);
    td_world_free(w);
    return 0;
}

static int landing_on_block(void) {
    // jump onto a 1-high platform, then run across it and fall off the end
    td_world *w = make_world("{\"type\":\"block\",\"x\":30,\"y\":0,\"props\":{\"w\":10,\"h\":1}}");
    TD_CHECK(w);
    unsigned ev = 0;
    run(w, 12, true, &ev); // hold to clear the front face and land on top
    TD_CHECK_MSG(!w->dead, "should not die (wall face at ground level?)");
    TD_CHECK(w->player.x > 41 * TD_TILE);
    td_world_free(w);
    return 0;
}

static int pit_fall_and_jump_over(void) {
    // 2-wide pit at x=30: without jumping the player falls in and dies
    {
        td_world *w = make_world("{\"type\":\"pit\",\"x\":30,\"y\":0,\"props\":{\"w\":2}}");
        TD_CHECK(w);
        run(w, 10, false, NULL);
        TD_CHECK(w->dead && w->death_kind == TD_DEATH_FALL);
        td_world_free(w);
    }
    // holding jump clears it easily
    {
        td_world *w = make_world("{\"type\":\"pit\",\"x\":30,\"y\":0,\"props\":{\"w\":2}}");
        TD_CHECK(w);
        run(w, 10, true, NULL);
        TD_CHECK(!w->dead);
        td_world_free(w);
    }
    return 0;
}

static int pad_launch(void) {
    // pad with power 1.5 at x=30 launches higher than a normal jump
    td_world *w = make_world("{\"type\":\"pad\",\"x\":30,\"y\":0,\"props\":{\"power\":1.5}}");
    TD_CHECK(w);
    unsigned ev = 0;
    float peak = 0;
    for (int i = 0; i < 240 * 14; i++) {
        ev |= td_world_step(w, TD_DT, false);
        if (w->player.y < peak) peak = w->player.y;
        if (w->dead) break;
    }
    TD_CHECK(ev & TD_EV_PAD);
    TD_CHECK(!w->dead);
    // v = 870*1.5 -> height = 1305^2/5200 = 327.5
    TD_CHECK_NEAR(peak, -(1305.0f * 1305.0f) / (2 * TD_GRAVITY), 4.0);
    td_world_free(w);
    return 0;
}

static int checkpoint_respawn(void) {
    td_world *w = make_world(
        "{\"type\":\"checkpoint\",\"x\":20,\"y\":0},"
        "{\"type\":\"spike\",\"x\":40,\"y\":0}");
    TD_CHECK(w);
    unsigned ev = 0;
    run(w, 10, false, &ev);
    TD_CHECK(w->dead);
    TD_CHECK(ev & TD_EV_CHECKPOINT);
    // respawn: back at the checkpoint, not the start
    td_world_respawn(w);
    TD_CHECK_NEAR(w->player.x, 20.5 * TD_TILE, 1e-4);
    TD_CHECK_NEAR(w->player.y, 0.0, 1e-4);
    TD_CHECK(!w->dead);
    // activated when the player's box first touched the checkpoint box
    TD_CHECK_NEAR(w->time, (20 * TD_TILE - TD_PLAYER_W * 0.5f) / TD_BASE_SPEED, 0.02);
    td_world_free(w);
    return 0;
}

static int speed_portal(void) {
    td_world *w = make_world(
        "{\"type\":\"speed\",\"x\":10,\"y\":0,\"props\":{\"speed\":2.0}}");
    TD_CHECK(w);
    unsigned ev = 0;
    run(w, 10, true, &ev);
    TD_CHECK(ev & TD_EV_SPEED);
    TD_CHECK_NEAR(w->speed_mult, 2.0, 1e-6);
    td_world_free(w);

    // analytic travel time matches the stepped simulation
    td_world *w2 = make_world(
        "{\"type\":\"speed\",\"x\":10,\"y\":0,\"props\":{\"speed\":2.0}}");
    TD_CHECK(w2);
    double t = td_world_time_at_x(w2, 30);
    TD_CHECK_NEAR(t, 10 * TD_TILE / 300.0 + 20 * TD_TILE / 600.0, 1e-6);
    td_world_free(w2);
    return 0;
}

static int finish_line(void) {
    td_world *w = make_world("{\"type\":\"finish\",\"x\":20,\"y\":0}");
    TD_CHECK(w);
    unsigned ev = 0;
    run(w, 10, false, &ev);
    TD_CHECK(w->finished);
    TD_CHECK(ev & TD_EV_FINISH);
    TD_CHECK_NEAR(td_world_progress(w), 1.0, 1e-6);
    td_world_free(w);
    return 0;
}

static int hold_autorejump(void) {
    td_world *w = make_world("");
    TD_CHECK(w);
    run(w, 3, true, NULL);
    TD_CHECK(w->player.jumps >= 4); // ~0.67 s per jump -> ~4 jumps in 3 s
    td_world_free(w);
    return 0;
}

static int coyote_time(void) {
    // walk off the end of a platform: jumping within TD_COYOTE still jumps
    td_world *w = make_world("{\"type\":\"block\",\"x\":10,\"y\":0,\"props\":{\"w\":2,\"h\":1}}");
    TD_CHECK(w);
    // teleport on top of the block
    td_world_start_at(w, 11, 0);
    TD_CHECK_NEAR(w->player.y, -TD_TILE, 1e-4);
    // walk off the right edge (no jump); stop once fully clear of the block
    // (the player box stays over the block until x > 12.35 tiles)
    for (int i = 0; i < 240; i++) {
        td_world_step(w, TD_DT, false);
        if (w->player.x > 12.45f * TD_TILE) break;
    }
    TD_CHECK(!w->player.grounded);
    TD_CHECK(w->player.coyote > 0 || w->player.y < 0);
    // press jump immediately after leaving the edge
    td_player_press(&w->player);
    unsigned ev = td_world_step(w, TD_DT, false);
    (void)ev;
    TD_CHECK(!w->player.grounded);
    TD_CHECK(w->player.vy < -TD_JUMP_V * 0.9f); // jumped (not falling)
    td_world_free(w);
    return 0;
}

static int playtest_seek(void) {
    td_world *w = make_world("{\"type\":\"spike\",\"x\":30,\"y\":0},{\"type\":\"finish\",\"x\":60,\"y\":0}");
    TD_CHECK(w);
    td_world_start_at(w, 40, 0);
    TD_CHECK_NEAR(w->player.x, 40 * TD_TILE, 1e-4);
    TD_CHECK_NEAR(w->time, 40 * TD_TILE / TD_BASE_SPEED, 1e-6);
    run(w, 10, false, NULL);
    TD_CHECK(w->finished);
    td_world_free(w);
    return 0;
}

static int ceiling_bonk(void) {
    // low ceiling above the floor: jumping bonks the head but does not kill
    td_world *w = make_world("{\"type\":\"block\",\"x\":12,\"y\":3,\"props\":{\"w\":16,\"h\":2}}");
    TD_CHECK(w);
    run(w, 10, true, NULL);
    TD_CHECK_MSG(!w->dead, "head bonk must not kill");
    TD_CHECK(w->finished || w->player.x > 30 * TD_TILE);
    td_world_free(w);
    return 0;
}

int suite_physics(void) {
    int fails = 0;
    printf("== suite_physics\n");
    if (gravity_and_fall()) fails++;
    if (jump_height()) fails++;
    if (spike_death_and_jump_over()) fails++;
    if (wall_crash()) fails++;
    if (landing_on_block()) fails++;
    if (pit_fall_and_jump_over()) fails++;
    if (pad_launch()) fails++;
    if (checkpoint_respawn()) fails++;
    if (speed_portal()) fails++;
    if (finish_line()) fails++;
    if (hold_autorejump()) fails++;
    if (coyote_time()) fails++;
    if (playtest_seek()) fails++;
    if (ceiling_bonk()) fails++;
    printf("   %s\n", fails ? "SOME CHECKS FAILED" : "all ok");
    return fails;
}
