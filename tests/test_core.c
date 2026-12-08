// tests/test_core.c — JSON parser/writer + SHA-256 + string builder
#include "core/json.h"
#include "core/sha256.h"
#include "test_framework.h"

#include <string.h>

static int json_basic(void) {
    char err[128];
    const char *src = "{\"a\":1,\"b\":[true,false,null],\"c\":\"hi\",\"d\":2.5}";
    td_json_val *v = td_json_parse(src, strlen(src), err, sizeof err);
    TD_CHECK_MSG(v, "parse failed: %s", err);
    TD_CHECK(v->type == TD_JSON_OBJECT);
    TD_CHECK(td_json_num(v, "a", -1) == 1.0);
    TD_CHECK(td_json_num(v, "d", -1) == 2.5);
    TD_CHECK_STR_EQ(td_json_str(v, "c", ""), "hi");
    const td_json_val *b = td_json_get(v, "b");
    TD_CHECK(b && b->type == TD_JSON_ARRAY && b->count == 3);
    TD_CHECK(b->items[0]->type == TD_JSON_BOOL && b->items[0]->num == 1);
    TD_CHECK(b->items[1]->type == TD_JSON_BOOL && b->items[1]->num == 0);
    TD_CHECK(b->items[2]->type == TD_JSON_NULL);
    td_json_free(v);
    return 0;
}

static int json_escapes(void) {
    char err[128];
    const char *src = "{\"s\":\"a\\\"b\\\\c\\n\\t\\u0041\\ud83d\\ude00\",\"t\":\"\\u00e9\"}";
    td_json_val *v = td_json_parse(src, strlen(src), err, sizeof err);
    TD_CHECK_MSG(v, "parse failed: %s", err);
    const char *s = td_json_str(v, "s", "");
    // A " B \ C \n \t A(0x41) + U+1F600 (4 utf8 bytes)
    TD_CHECK_STR_EQ(s, "a\"b\\c\n\tA\xF0\x9F\x98\x80");
    const char *t = td_json_str(v, "t", "");
    TD_CHECK_STR_EQ(t, "\xc3\xa9");
    td_json_free(v);
    return 0;
}

static int json_invalid(void) {
    const char *bad[] = {
        "",              "  ",            "{",            "}",
        "{\"a\":}",      "{\"a\" 1}",     "{\"a\":1,}",   "[1,2,",
        "[1,]",          "{'a':1}",       "\"unterminated",
        "{\"a\":\"b\\x\"}",               "{\"a\":01}",
        "{\"a\":1e999}", "{\"a\":nan}",    "{\"a\":-}",     "nul",
        "tru",           "1 2",           "{}}",           "[]extra",
        "{\"a\":\"\x01\"}", // raw control char
    };
    for (size_t i = 0; i < sizeof bad / sizeof bad[0]; i++) {
        char err[128] = {0};
        td_json_val *v = td_json_parse(bad[i], strlen(bad[i]), err, sizeof err);
        TD_CHECK_MSG(v == NULL, "expected failure for: %.30s", bad[i]);
    }
    return 0;
}

static int json_deep(void) {
    char err[128];
    char buf[300];
    int n = 0;
    for (int i = 0; i < 100; i++) n += snprintf(buf + n, sizeof buf - (size_t)n, "[");
    for (int i = 0; i < 100; i++) n += snprintf(buf + n, sizeof buf - (size_t)n, "]");
    td_json_val *v = td_json_parse(buf, (size_t)n, err, sizeof err);
    TD_CHECK_MSG(v == NULL, "depth limit (64) not enforced");
    return 0;
}

static int json_dup_keys(void) {
    char err[128];
    const char *src = "{\"k\":1,\"k\":2}";
    td_json_val *v = td_json_parse(src, strlen(src), err, sizeof err);
    TD_CHECK_MSG(v, "parse failed: %s", err);
    TD_CHECK(v->count == 1);
    TD_CHECK(td_json_num(v, "k", -1) == 2);
    td_json_free(v);
    return 0;
}

static int json_numbers(void) {
    char err[128];
    const char *src =
        "{\"i\":12345678901,\"n\":-0.25,\"e\":1.5e3,\"z\":0,\"neg\":-0}";
    td_json_val *v = td_json_parse(src, strlen(src), err, sizeof err);
    TD_CHECK_MSG(v, "parse failed: %s", err);
    TD_CHECK(td_json_num(v, "i", -1) == 12345678901.0);
    TD_CHECK(td_json_num(v, "n", -1) == -0.25);
    TD_CHECK(td_json_num(v, "e", -1) == 1500.0);
    TD_CHECK(td_json_num(v, "z", -1) == 0.0);
    TD_CHECK(td_json_num(v, "neg", -1) == 0.0);
    TD_CHECK(td_json_int(v, "i", -1) == -1); // out of int range -> default
    td_json_free(v);
    return 0;
}

static int sha256_vectors(void) {
    char hex[TD_SHA256_HEX];
    td_sha256_hex("", 0, hex);
    TD_CHECK_STR_EQ(hex, "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855");
    td_sha256_hex("abc", 3, hex);
    TD_CHECK_STR_EQ(hex, "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad");
    td_sha256_hex("The quick brown fox jumps over the lazy dog", 43, hex);
    TD_CHECK_STR_EQ(hex, "d7a8fbb307d7809469ca9abcb0082e4f8d5651e46d3cdb762d02d0bf37c9e592");
    return 0;
}

static int sb_roundtrip(void) {
    td_sb sb;
    td_sb_init(&sb);
    TD_CHECK(td_sb_printf(&sb, "%d-%.10g-%s", 42, 0.1, "x"));
    TD_CHECK_STR_EQ(sb.buf, "42-0.1-x");
    td_sb_putc(&sb, '!');
    TD_CHECK_STR_EQ(sb.buf, "42-0.1-x!");
    td_sb_put_json_str(&sb, "a\"b\nc");
    TD_CHECK_STR_EQ(sb.buf, "42-0.1-x!\"a\\\"b\\nc\"");
    td_sb_free(&sb);
    return 0;
}

int suite_core(void) {
    int fails = 0;
    printf("== suite_core\n");
    if (json_basic()) fails++;
    if (json_escapes()) fails++;
    if (json_invalid()) fails++;
    if (json_deep()) fails++;
    if (json_dup_keys()) fails++;
    if (json_numbers()) fails++;
    if (sha256_vectors()) fails++;
    if (sb_roundtrip()) fails++;
    printf("   %s\n", fails ? "SOME CHECKS FAILED" : "all ok");
    return fails;
}
