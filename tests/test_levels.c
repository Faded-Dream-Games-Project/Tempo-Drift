// tests/test_levels.c — level parsing, validation, serialization
// + campaign completability (auto-jump bot with death-lookahead)
#include "game/world.h"
#include "levels/level.h"
#include "core/json.h"
#include "test_framework.h"

#include <dirent.h>
#include <stdlib.h>
#include <string.h>

static const char *VALID_LEVEL =
    "{\n"
    "  \"version\": 1,\n"
    "  \"meta\": {\"name\": \"Test Run\", \"author\": \"Bot\", \"difficulty\": 2},\n"
    "  \"music\": {\"title\": \"Song\", \"artist\": \"Maker\", \"file\": \"song.wav\",\n"
    "             \"duration\": 61.5, \"sha256\": \"00112233445566778899aabbccddeeff00112233445566778899aabbccddeeff\"},\n"
    "  \"objects\": [\n"
    "    {\"type\": \"spike\", \"x\": 30, \"y\": 0},\n"
    "    {\"type\": \"block\", \"x\": 40, \"y\": 0, \"props\": {\"w\": 3, \"h\": 1}},\n"
    "    {\"type\": \"spike\", \"x\": 50, \"y\": 1, \"rot\": 180, \"props\": {\"small\": true}},\n"
    "    {\"type\": \"pad\", \"x\": 60, \"y\": 0, \"props\": {\"power\": 1.8}},\n"
    "    {\"type\": \"pit\", \"x\": 70, \"y\": 0, \"props\": {\"w\": 2}},\n"
    "    {\"type\": \"speed\", \"x\": 80, \"y\": 0, \"props\": {\"speed\": 1.5}},\n"
    "    {\"type\": \"checkpoint\", \"x\": 90, \"y\": 0},\n"
    "    {\"type\": \"bg_color\", \"x\": 100, \"y\": 0, \"props\": {\"color\": \"#224466\"}},\n"
    "    {\"type\": \"finish\", \"x\": 120, \"y\": 0}\n"
    "  ]\n"
    "}\n";

static int valid_roundtrip(void) {
    char err[256] = {0};
    td_level *lvl = td_level_parse(VALID_LEVEL, err, sizeof err);
    TD_CHECK_MSG(lvl, "load failed: %s", err);
    TD_CHECK_STR_EQ(lvl->name, "Test Run");
    TD_CHECK_STR_EQ(lvl->author, "Bot");
    TD_CHECK(lvl->difficulty == 2);
    TD_CHECK(lvl->has_music);
    TD_CHECK_STR_EQ(lvl->music_title, "Song");
    TD_CHECK_NEAR(lvl->music_duration, 61.5, 1e-9);
    TD_CHECK(lvl->n_objs == 9);

    // objects sorted by x, fields mapped
    TD_CHECK(lvl->objs[0].type == TD_OBJ_SPIKE && lvl->objs[0].x == 30);
    TD_CHECK(lvl->objs[2].type == TD_OBJ_SPIKE && lvl->objs[2].rot == 180 &&
             lvl->objs[2].small && lvl->objs[2].y == 1);
    TD_CHECK(lvl->objs[1].type == TD_OBJ_BLOCK && lvl->objs[1].w == 3 &&
             lvl->objs[1].h == 1);
    TD_CHECK(lvl->objs[3].type == TD_OBJ_PAD && lvl->objs[3].power == 1.8f);
    TD_CHECK(lvl->objs[4].type == TD_OBJ_PIT && lvl->objs[4].w == 2);
    TD_CHECK(lvl->objs[5].type == TD_OBJ_PORTAL_SPEED && lvl->objs[5].speed == 1.5f);
    TD_CHECK(lvl->objs[6].type == TD_OBJ_CHECKPOINT);
    TD_CHECK(lvl->objs[7].type == TD_OBJ_BG_COLOR && lvl->objs[7].color == 0x224466);
    TD_CHECK(lvl->objs[8].type == TD_OBJ_FINISH);

    // serialize -> parse -> identical serialize
    char *json1 = td_level_to_json(lvl);
    TD_CHECK(json1);
    td_level *lvl2 = td_level_parse(json1, err, sizeof err);
    TD_CHECK_MSG(lvl2, "re-parse failed: %s", err);
    char *json2 = td_level_to_json(lvl2);
    TD_CHECK(json2);
    TD_CHECK_STR_EQ(json1, json2);
    TD_CHECK(lvl2->n_objs == lvl->n_objs);
    TD_CHECK(lvl2->objs[1].w == 3 && lvl2->objs[1].h == 1);
    TD_CHECK(lvl2->objs[3].power == 1.8f);
    TD_CHECK(lvl2->objs[7].color == 0x224466);
    free(json1);
    free(json2);
    td_level_free(lvl);
    td_level_free(lvl2);
    return 0;
}

static int rejects(const char *json, const char *needles) {
    char err[256] = {0};
    td_level *lvl = td_level_parse(json, err, sizeof err);
    TD_CHECK_MSG(lvl == NULL, "expected rejection, but loaded fine");
    TD_CHECK_MSG(strstr(err, needles) != NULL, "error '%s' lacks '%s'", err, needles);
    return 0;
}

static int validation_rules(void) {
    int fails = 0;
    struct {
        const char *json;
        const char *err_needle;
    } cases[] = {
        {"{\"version\":2,\"meta\":{\"name\":\"x\"},\"objects\":[]}", "version"},
        {"{\"meta\":{\"name\":\"x\"},\"objects\":[]}", "version"},
        {"{\"version\":1,\"objects\":[]}", "meta"},
        {"{\"version\":1,\"meta\":{\"name\":\"\"},\"objects\":[]}", "name"},
        {"{\"version\":1,\"meta\":{\"name\":\"x\",\"difficulty\":6},\"objects\":[]}", "difficulty"},
        {"{\"version\":1,\"meta\":{\"name\":\"x\"},\"objects\":{}}", "objects"},
        {"{\"version\":1,\"meta\":{\"name\":\"x\"},\"objects\":[{\"type\":\"nope\",\"x\":1,\"y\":0}]}", "unknown object"},
        {"{\"version\":1,\"meta\":{\"name\":\"x\"},\"objects\":[{\"type\":\"spike\",\"x\":1,\"y\":0,\"rot\":45}]}", "rot"},
        {"{\"version\":1,\"meta\":{\"name\":\"x\"},\"objects\":[{\"type\":\"pad\",\"x\":1,\"y\":0,\"props\":{\"power\":9}}]}", "power"},
        {"{\"version\":1,\"meta\":{\"name\":\"x\"},\"objects\":[{\"type\":\"block\",\"x\":1,\"y\":0,\"props\":{\"w\":0}}]}", "w/h"},
        {"{\"version\":1,\"meta\":{\"name\":\"x\"},\"objects\":[{\"type\":\"block\",\"x\":1,\"y\":0,\"props\":{\"w\":99}}]}", "w/h"},
        {"{\"version\":1,\"meta\":{\"name\":\"x\"},\"objects\":[{\"type\":\"pit\",\"x\":1,\"y\":2}]}", "pit y"},
        {"{\"version\":1,\"meta\":{\"name\":\"x\"},\"objects\":[{\"type\":\"pit\",\"x\":1,\"y\":0,\"props\":{\"w\":12}}]}", "pit w"},
        {"{\"version\":1,\"meta\":{\"name\":\"x\"},\"objects\":[{\"type\":\"speed\",\"x\":1,\"y\":0,\"props\":{\"speed\":9}}]}", "speed"},
        {"{\"version\":1,\"meta\":{\"name\":\"x\"},\"objects\":[{\"type\":\"bg_color\",\"x\":1,\"y\":0}]}", "bg_color"},
        {"{\"version\":1,\"meta\":{\"name\":\"x\"},\"objects\":[{\"type\":\"finish\",\"x\":1},{\"type\":\"finish\",\"x\":9}]}", "finish"},
        {"{\"version\":1,\"meta\":{\"name\":\"x\"},\"objects\":[{\"type\":\"spike\",\"x\":999999,\"y\":0}]}", "x out of range"},
        {"{\"version\":1,\"meta\":{\"name\":\"x\"},\"objects\":[{\"type\":\"spike\",\"y\":0}]}", "missing 'x'"},
        {"{\"version\":1,\"meta\":{\"name\":\"x\"},\"objects\":[{\"type\":\"spike\",\"x\":1,\"y\":-9}]}", "y out of range"},
        {"{\"version\":1,\"meta\":{\"name\":\"x\"},\"music\":{\"artist\":\"a\"},\"objects\":[]}", "music.title"},
        {"{\"version\":1,\"meta\":{\"name\":\"x\"},\"music\":{\"title\":\"t\",\"duration\":1},\"objects\":[]}", "sha256"},
        {"{\"version\":1,\"meta\":{\"name\":\"x\"},\"music\":{\"title\":\"t\",\"duration\":99999,\"sha256\":\"00112233445566778899aabbccddeeff00112233445566778899aabbccddeeff\"},\"objects\":[]}", "duration"},
        {"not json at all", "invalid JSON"},
        {"{\"version\":1,\"meta\":{\"name\":\"x\"},\"objects\":[1,2,3]}", "JSON object"},
    };
    for (size_t i = 0; i < sizeof cases / sizeof cases[0]; i++) {
        if (rejects(cases[i].json, cases[i].err_needle)) {
            fails++;
            break;
        }
    }
    return fails;
}

static int rejects_huge(void) {
    // 20001 objects must be rejected; 1000 must pass.
    td_sb sb;
    td_sb_init(&sb);
    td_sb_puts(&sb, "{\"version\":1,\"meta\":{\"name\":\"big\"},\"objects\":[");
    for (int i = 0; i < 20001; i++)
        td_sb_printf(&sb, "%s{\"type\":\"spike\",\"x\":%d,\"y\":0}", i ? "," : "", i);
    td_sb_puts(&sb, "]}");
    char err[256] = {0};
    td_level *lvl = td_level_parse(sb.buf, err, sizeof err);
    td_sb_free(&sb);
    TD_CHECK_MSG(lvl == NULL, "20001 objects must be rejected");
    TD_CHECK_MSG(strstr(err, "too many objects"), "unexpected error: %s", err);

    td_sb sb2;
    td_sb_init(&sb2);
    td_sb_puts(&sb2, "{\"version\":1,\"meta\":{\"name\":\"big\"},\"objects\":[");
    for (int i = 0; i < 1000; i++)
        td_sb_printf(&sb2, "%s{\"type\":\"spike\",\"x\":%d,\"y\":0}", i ? "," : "", i);
    td_sb_puts(&sb2, "]}");
    td_level *lvl2 = td_level_parse(sb2.buf, err, sizeof err);
    td_sb_free(&sb2);
    TD_CHECK_MSG(lvl2, "1000 objects must load: %s", err);
    td_level_free(lvl2);
    return 0;
}

static int end_x_and_save(void) {
    char err[256] = {0};
    td_level *lvl = td_level_parse(VALID_LEVEL, err, sizeof err);
    TD_CHECK_MSG(lvl, "load failed: %s", err);
    TD_CHECK_NEAR(td_level_end_x(lvl), 121.0f, 1e-6); // finish at 120 + 1

    const char *path = "build/test_level_tmp.json";
    TD_CHECK(td_level_save_file(lvl, path) == 0);
    char err2[256] = {0};
    td_level *back = td_level_load_file(path, err2, sizeof err2);
    TD_CHECK_MSG(back, "reload failed: %s", err2);
    TD_CHECK_STR_EQ(back->name, "Test Run");
    td_level_free(back);
    td_level_free(lvl);

    td_level *nope = td_level_load_file("build/definitely-missing.json", err2, sizeof err2);
    TD_CHECK(nope == NULL && err2[0] != '\0');
    return 0;
}

// --- campaign completability: auto-jump bot --------------------------------
//
// The bot plays the way a cautious human does: whenever it is on the ground
// and NOT jumping would kill it within the lookahead window, it jumps (and
// holds through the jump). Every shipped campaign level must be beatable by
// this bot, which guarantees the levels are physically completable.

#define BOT_PAD_SNAP 8192

typedef struct {
    td_player player;
    double time;
    bool dead;
    bool finished;
    td_death_kind dk;
    int active_checkpoint;
    float spawn_x, spawn_y;
    double spawn_time;
    unsigned char pad_used[BOT_PAD_SNAP];
} bot_snap;

static void bot_save(const td_world *w, bot_snap *s) {
    s->player = w->player;
    s->time = w->time;
    s->dead = w->dead;
    s->finished = w->finished;
    s->dk = w->death_kind;
    s->active_checkpoint = w->active_checkpoint;
    s->spawn_x = w->spawn_x;
    s->spawn_y = w->spawn_y;
    s->spawn_time = w->spawn_time;
    memcpy(s->pad_used, w->pad_used, (size_t)w->pad_used_valid);
}

static void bot_restore(td_world *w, const bot_snap *s) {
    w->player = s->player;
    w->time = s->time;
    w->dead = s->dead;
    w->finished = s->finished;
    w->death_kind = s->dk;
    w->active_checkpoint = s->active_checkpoint;
    w->spawn_x = s->spawn_x;
    w->spawn_y = s->spawn_y;
    w->spawn_time = s->spawn_time;
    memcpy(w->pad_used, s->pad_used, (size_t)w->pad_used_valid);
}


static bool dies_with(td_world *w, bool jump_now, double seconds) {
    bot_snap snap;
    bot_save(w, &snap);
    bool died = false;
    if (jump_now) td_world_step(w, TD_DT, true); // take the jump immediately
    int steps = (int)(seconds / TD_DT);
    for (int i = 0; i < steps; i++) {
        if (td_world_step(w, TD_DT, false) & TD_EV_DEATH) {
            died = true;
            break;
        }
    }
    bot_restore(w, &snap);
    return died;
}

static int bot_beats_level(const td_level *lvl, double *out_time, float *out_x) {
    td_world w;
    if (!td_world_init(&w, lvl)) return 0;
    TD_CHECK_MSG(w.pad_used_valid <= BOT_PAD_SNAP, "level too big for the bot snapshot");
    double limit = td_world_time_at_x(&w, td_level_end_x(lvl)) + 5.0;
    bool finished = false;
    while (w.time < limit) {
        bool hold = w.player.grounded && dies_with(&w, false, 0.55) &&
                    !dies_with(&w, true, 0.80);
        unsigned ev = td_world_step(&w, TD_DT, hold);
        if (ev & TD_EV_DEATH) {
            TD_FAIL("bot died at x=%.1f tiles (time %.2fs)",
                    w.player.x / TD_TILE, w.time);
        }
        if (ev & TD_EV_FINISH) {
            finished = true;
            break;
        }
    }
    if (out_time) *out_time = w.time;
    if (out_x) *out_x = w.player.x / TD_TILE;
    td_world_free(&w);
    TD_CHECK_MSG(finished, "bot timed out without finishing"); // returns 1 on fail
    return 0; // the bot finished the level
}

static int campaign_completable(void) {
    // run from the repository root (make test)
    const char *dir = "levels/campaign";
    DIR *d = opendir(dir);
    TD_CHECK_MSG(d, "cannot open %s (run tests from the repo root)", dir);
    if (!d) return 1;
    struct dirent *e;
    int checked = 0;
    while ((e = readdir(d)) != NULL) {
        size_t len = strlen(e->d_name);
        if (len < 6 || strcmp(e->d_name + len - 5, ".json") != 0) continue;
        char path[512];
        snprintf(path, sizeof path, "%s/%s", dir, e->d_name);
        char err[256] = {0};
        td_level *lvl = td_level_load_file(path, err, sizeof err);
        TD_CHECK_MSG(lvl, "%s failed to load: %s", path, err);
        if (!lvl) continue;
        double t = 0;
        float x = 0;
        if (bot_beats_level(lvl, &t, &x)) {
            td_level_free(lvl);
            return 1;
        }
        printf("   bot beat %-28s in %6.2fs (%d tiles)\n", e->d_name, t, (int)x);
        td_level_free(lvl);
        checked++;
    }
    closedir(d);
    TD_CHECK_MSG(checked >= 3, "expected at least 3 campaign levels, found %d", checked);
    return 0;
}

int suite_levels(void) {
    int fails = 0;
    printf("== suite_levels\n");
    if (valid_roundtrip()) fails++;
    if (validation_rules()) fails++;
    if (rejects_huge()) fails++;
    if (end_x_and_save()) fails++;
    printf("== suite_campaign (bot completability)\n");
    if (campaign_completable()) fails++;
    printf("   %s\n", fails ? "SOME CHECKS FAILED" : "all ok");
    return fails;
}
