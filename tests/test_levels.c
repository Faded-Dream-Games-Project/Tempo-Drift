// tests/test_levels.c — level parsing, validation, serialization
#include "levels/level.h"
#include "core/json.h"
#include "test_framework.h"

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

int suite_levels(void) {
    int fails = 0;
    printf("== suite_levels\n");
    if (valid_roundtrip()) fails++;
    if (validation_rules()) fails++;
    if (rejects_huge()) fails++;
    if (end_x_and_save()) fails++;
    printf("   %s\n", fails ? "SOME CHECKS FAILED" : "all ok");
    return fails;
}
