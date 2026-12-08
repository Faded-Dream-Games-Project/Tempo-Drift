// core/json.c — hardened JSON parser + string builder implementation
#include "core/json.h"
#include "core/log.h"

#include <ctype.h>
#include <errno.h>
#include <math.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define JSON_MAX_DEPTH 64
#define JSON_MAX_VALUES 200000
#define JSON_MAX_STRING (1u * 1024u * 1024u)

typedef struct {
    const char *p, *end;
    int depth;
    size_t values;
    int line;
    int col;
    char *err;
    size_t errsz;
    bool failed;
} jparser;

static void jp_fail(jparser *jp, const char *fmt, ...)
    __attribute__((format(printf, 2, 3)));

static void jp_fail(jparser *jp, const char *fmt, ...) {
    if (jp->failed) return;
    jp->failed = true;
    if (jp->err && jp->errsz > 0) {
        va_list ap;
        va_start(ap, fmt);
        snprintf(jp->err, jp->errsz, "line %d, column %d: ", jp->line, jp->col);
        size_t used = strlen(jp->err);
        vsnprintf(jp->err + used, jp->errsz - used, fmt, ap);
        va_end(ap);
    }
}

static void jp_advance(jparser *jp) {
    if (jp->p < jp->end) {
        if (*jp->p == '\n') {
            jp->line++;
            jp->col = 1;
        } else {
            jp->col++;
        }
        jp->p++;
    }
}

static void jp_skip_ws(jparser *jp) {
    while (jp->p < jp->end) {
        char c = *jp->p;
        if (c == ' ' || c == '\t' || c == '\n' || c == '\r')
            jp_advance(jp);
        else
            break;
    }
}

static td_json_val *jp_value(jparser *jp);

static td_json_val *jp_new(jparser *jp, td_json_type t) {
    if (jp->failed) return NULL;
    if (++jp->values > JSON_MAX_VALUES) {
        jp_fail(jp, "too many JSON values (limit %d)", JSON_MAX_VALUES);
        return NULL;
    }
    td_json_val *v = calloc(1, sizeof *v);
    if (!v) {
        jp_fail(jp, "out of memory");
        return NULL;
    }
    v->type = t;
    return v;
}

static bool utf8_encode(unsigned int cp, char *out, int *outlen) {
    if (cp <= 0x7f) {
        out[0] = (char)cp;
        *outlen = 1;
    } else if (cp <= 0x7ff) {
        out[0] = (char)(0xc0 | (cp >> 6));
        out[1] = (char)(0x80 | (cp & 0x3f));
        *outlen = 2;
    } else if (cp <= 0xffff) {
        out[0] = (char)(0xe0 | (cp >> 12));
        out[1] = (char)(0x80 | ((cp >> 6) & 0x3f));
        out[2] = (char)(0x80 | (cp & 0x3f));
        *outlen = 3;
    } else if (cp <= 0x10ffff) {
        out[0] = (char)(0xf0 | (cp >> 18));
        out[1] = (char)(0x80 | ((cp >> 12) & 0x3f));
        out[2] = (char)(0x80 | ((cp >> 6) & 0x3f));
        out[3] = (char)(0x80 | (cp & 0x3f));
        *outlen = 4;
    } else {
        return false;
    }
    return true;
}

static int hexval(char c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

static unsigned int jp_hex4(jparser *jp) {
    unsigned int v = 0;
    for (int i = 0; i < 4; i++) {
        if (jp->p >= jp->end) {
            jp_fail(jp, "truncated \\u escape");
            return 0;
        }
        int h = hexval(*jp->p);
        if (h < 0) {
            jp_fail(jp, "invalid \\u escape");
            return 0;
        }
        v = (v << 4) | (unsigned int)h;
        jp_advance(jp);
    }
    return v;
}

static char *jp_string_raw(jparser *jp) {
    // expects *jp->p == '"'
    jp_advance(jp); // opening quote
    size_t cap = 32, len = 0;
    char *out = malloc(cap);
    if (!out) {
        jp_fail(jp, "out of memory");
        return NULL;
    }
    bool ok = true;
    while (!jp->failed) {
        if (jp->p >= jp->end) {
            jp_fail(jp, "unterminated string");
            break;
        }
        char c = *jp->p;
        if (c == '"') {
            jp_advance(jp);
            break;
        }
        if ((unsigned char)c < 0x20) {
            jp_fail(jp, "unescaped control character in string");
            break;
        }
        if (len >= JSON_MAX_STRING) {
            jp_fail(jp, "string too long (limit %u bytes)", JSON_MAX_STRING);
            break;
        }
        if (len + 5 >= cap) { // room for worst-case utf8 + NUL
            cap *= 2;
            char *re = realloc(out, cap);
            if (!re) {
                jp_fail(jp, "out of memory");
                break;
            }
            out = re;
        }
        if (c != '\\') {
            out[len++] = c;
            jp_advance(jp);
            continue;
        }
        jp_advance(jp); // backslash
        if (jp->p >= jp->end) {
            jp_fail(jp, "truncated escape");
            break;
        }
        char e = *jp->p;
        jp_advance(jp);
        switch (e) {
        case '"': out[len++] = '"'; break;
        case '\\': out[len++] = '\\'; break;
        case '/': out[len++] = '/'; break;
        case 'b': out[len++] = '\b'; break;
        case 'f': out[len++] = '\f'; break;
        case 'n': out[len++] = '\n'; break;
        case 'r': out[len++] = '\r'; break;
        case 't': out[len++] = '\t'; break;
        case 'u': {
            unsigned int cp = jp_hex4(jp);
            if (jp->failed) break;
            if (cp >= 0xd800 && cp <= 0xdbff) {
                // high surrogate: expect \uDC00-\uDFFF next
                if (jp->p + 1 < jp->end && jp->p[0] == '\\' && jp->p[1] == 'u') {
                    jp_advance(jp);
                    jp_advance(jp);
                    unsigned int lo = jp_hex4(jp);
                    if (jp->failed) break;
                    if (lo < 0xdc00 || lo > 0xdfff) {
                        jp_fail(jp, "invalid low surrogate");
                        break;
                    }
                    cp = 0x10000 + ((cp - 0xd800) << 10) + (lo - 0xdc00);
                } else {
                    jp_fail(jp, "lone high surrogate");
                    break;
                }
            } else if (cp >= 0xdc00 && cp <= 0xdfff) {
                jp_fail(jp, "lone low surrogate");
                break;
            }
            char u8[5];
            int u8len = 0;
            if (!utf8_encode(cp, u8, &u8len)) {
                jp_fail(jp, "invalid codepoint");
                break;
            }
            for (int i = 0; i < u8len; i++) out[len++] = u8[i];
            break;
        }
        default:
            jp_fail(jp, "invalid escape '\\%c'", e);
            ok = false;
            break;
        }
        if (!ok) break;
    }
    if (jp->failed) {
        free(out);
        return NULL;
    }
    out[len] = '\0';
    return out;
}

static td_json_val *jp_number(jparser *jp) {
    const char *start = jp->p;
    // scan a JSON-conformant number: -?(0|[1-9][0-9]*)(\.[0-9]+)?([eE][+-]?[0-9]+)?
    if (jp->p < jp->end && *jp->p == '-') jp_advance(jp);
    if (jp->p >= jp->end || !isdigit((unsigned char)*jp->p)) {
        jp_fail(jp, "invalid number");
        return NULL;
    }
    if (*jp->p == '0') {
        jp_advance(jp);
        if (jp->p < jp->end && isdigit((unsigned char)*jp->p)) {
            jp_fail(jp, "leading zeros are not allowed");
            return NULL;
        }
    } else {
        while (jp->p < jp->end && isdigit((unsigned char)*jp->p)) jp_advance(jp);
    }
    if (jp->p < jp->end && *jp->p == '.') {
        jp_advance(jp);
        if (jp->p >= jp->end || !isdigit((unsigned char)*jp->p)) {
            jp_fail(jp, "digits required after decimal point");
            return NULL;
        }
        while (jp->p < jp->end && isdigit((unsigned char)*jp->p)) jp_advance(jp);
    }
    if (jp->p < jp->end && (*jp->p == 'e' || *jp->p == 'E')) {
        jp_advance(jp);
        if (jp->p < jp->end && (*jp->p == '+' || *jp->p == '-')) jp_advance(jp);
        if (jp->p >= jp->end || !isdigit((unsigned char)*jp->p)) {
            jp_fail(jp, "digits required in exponent");
            return NULL;
        }
        while (jp->p < jp->end && isdigit((unsigned char)*jp->p)) jp_advance(jp);
    }
    size_t n = (size_t)(jp->p - start);
    if (n > 400) {
        jp_fail(jp, "number too long");
        return NULL;
    }
    char tmp[401];
    memcpy(tmp, start, n);
    tmp[n] = '\0';
    errno = 0;
    char *endp = NULL;
    double d = strtod(tmp, &endp);
    if (endp != tmp + n || errno == ERANGE || !isfinite(d)) {
        jp_fail(jp, "number out of range");
        return NULL;
    }
    td_json_val *v = jp_new(jp, TD_JSON_NUMBER);
    if (!v) return NULL;
    v->num = d;
    return v;
}

static bool jp_keyword(jparser *jp, const char *kw) {
    size_t n = strlen(kw);
    if ((size_t)(jp->end - jp->p) < n || memcmp(jp->p, kw, n) != 0) return false;
    jp->p += n; // keywords contain no newlines
    jp->col += (int)n;
    return true;
}

static td_json_val *jp_value(jparser *jp) {
    jp_skip_ws(jp);
    if (jp->failed) return NULL;
    if (jp->p >= jp->end) {
        jp_fail(jp, "unexpected end of input");
        return NULL;
    }
    if (jp->depth >= JSON_MAX_DEPTH) {
        jp_fail(jp, "nesting too deep (limit %d)", JSON_MAX_DEPTH);
        return NULL;
    }
    char c = *jp->p;
    if (c == '{') {
        jp_advance(jp);
        td_json_val *v = jp_new(jp, TD_JSON_OBJECT);
        if (!v) return NULL;
        jp_skip_ws(jp);
        if (jp->p < jp->end && *jp->p == '}') {
            jp_advance(jp);
            return v;
        }
        jp->depth++;
        for (;;) {
            jp_skip_ws(jp);
            if (jp->failed) break;
            if (jp->p >= jp->end || *jp->p != '"') {
                jp_fail(jp, "expected object key");
                break;
            }
            char *key = jp_string_raw(jp);
            if (jp->failed) break;
            jp_skip_ws(jp);
            if (jp->p >= jp->end || *jp->p != ':') {
                free(key);
                jp_fail(jp, "expected ':' after key");
                break;
            }
            jp_advance(jp);
            td_json_val *val = jp_value(jp);
            if (jp->failed) {
                free(key);
                break;
            }
            // duplicate keys: last wins
            bool replaced = false;
            for (size_t i = 0; i < v->count; i++) {
                if (strcmp(v->keys[i], key) == 0) {
                    td_json_free(v->items[i]);
                    v->items[i] = val;
                    replaced = true;
                    break;
                }
            }
            if (!replaced) {
                if (v->count == v->cap) {
                    size_t nc = v->cap ? v->cap * 2 : 8;
                    char **nk = realloc(v->keys, nc * sizeof *nk);
                    td_json_val **ni = realloc(v->items, nc * sizeof *ni);
                    if (!nk || !ni) {
                        free(nk);
                        free(ni);
                        free(key);
                        td_json_free(val);
                        jp_fail(jp, "out of memory");
                        break;
                    }
                    v->keys = nk;
                    v->items = ni;
                    v->cap = nc;
                }
                v->keys[v->count] = key;
                v->items[v->count] = val;
                v->count++;
            } else {
                free(key);
            }
            jp_skip_ws(jp);
            if (jp->p < jp->end && *jp->p == ',') {
                jp_advance(jp);
                continue;
            }
            if (jp->p < jp->end && *jp->p == '}') {
                jp_advance(jp);
                break;
            }
            jp_fail(jp, "expected ',' or '}' in object");
            break;
        }
        jp->depth--;
        if (jp->failed) {
            td_json_free(v);
            return NULL;
        }
        return v;
    }
    if (c == '[') {
        jp_advance(jp);
        td_json_val *v = jp_new(jp, TD_JSON_ARRAY);
        if (!v) return NULL;
        jp_skip_ws(jp);
        if (jp->p < jp->end && *jp->p == ']') {
            jp_advance(jp);
            return v;
        }
        jp->depth++;
        for (;;) {
            td_json_val *item = jp_value(jp);
            if (jp->failed) break;
            if (v->count == v->cap) {
                size_t nc = v->cap ? v->cap * 2 : 8;
                td_json_val **ni = realloc(v->items, nc * sizeof *ni);
                if (!ni) {
                    td_json_free(item);
                    jp_fail(jp, "out of memory");
                    break;
                }
                v->items = ni;
                v->cap = nc;
            }
            v->items[v->count++] = item;
            jp_skip_ws(jp);
            if (jp->p < jp->end && *jp->p == ',') {
                jp_advance(jp);
                continue;
            }
            if (jp->p < jp->end && *jp->p == ']') {
                jp_advance(jp);
                break;
            }
            jp_fail(jp, "expected ',' or ']' in array");
            break;
        }
        jp->depth--;
        if (jp->failed) {
            td_json_free(v);
            return NULL;
        }
        return v;
    }
    if (c == '"') {
        char *s = jp_string_raw(jp);
        if (jp->failed) return NULL;
        td_json_val *v = jp_new(jp, TD_JSON_STRING);
        if (!v) {
            free(s);
            return NULL;
        }
        v->str = s;
        return v;
    }
    if (c == 't') {
        if (!jp_keyword(jp, "true")) {
            jp_fail(jp, "invalid token");
            return NULL;
        }
        td_json_val *v = jp_new(jp, TD_JSON_BOOL);
        if (!v) return NULL;
        v->num = 1;
        return v;
    }
    if (c == 'f') {
        if (!jp_keyword(jp, "false")) {
            jp_fail(jp, "invalid token");
            return NULL;
        }
        td_json_val *v = jp_new(jp, TD_JSON_BOOL);
        if (!v) return NULL;
        v->num = 0;
        return v;
    }
    if (c == 'n') {
        if (!jp_keyword(jp, "null")) {
            jp_fail(jp, "invalid token");
            return NULL;
        }
        return jp_new(jp, TD_JSON_NULL);
    }
    if (c == '-' || isdigit((unsigned char)c)) return jp_number(jp);
    jp_fail(jp, "unexpected character '%c'", c);
    return NULL;
}

td_json_val *td_json_parse(const char *text, size_t len, char *err, size_t errsz) {
    jparser jp = {
        .p = text, .end = text + len, .depth = 0, .values = 0,
        .line = 1, .col = 1, .err = err, .errsz = errsz, .failed = false,
    };
    if (err && errsz) err[0] = '\0';
    td_json_val *v = jp_value(&jp);
    if (!jp.failed && v) {
        jp_skip_ws(&jp);
        if (jp.p != jp.end) jp_fail(&jp, "trailing characters after JSON value");
    }
    if (jp.failed) {
        td_json_free(v);
        return NULL;
    }
    return v;
}

void td_json_free(td_json_val *v) {
    if (!v) return;
    if (v->type == TD_JSON_OBJECT) {
        for (size_t i = 0; i < v->count; i++) {
            free(v->keys[i]);
            td_json_free(v->items[i]);
        }
        free(v->keys);
        free(v->items);
        free(v->str); // unused for objects, but safe
    } else if (v->type == TD_JSON_ARRAY) {
        for (size_t i = 0; i < v->count; i++) td_json_free(v->items[i]);
        free(v->items);
        free(v->keys); // unused, but safe
        free(v->str);
    } else {
        free(v->str);
    }
    free(v);
}

const td_json_val *td_json_get(const td_json_val *v, const char *key) {
    if (!v || v->type != TD_JSON_OBJECT) return NULL;
    for (size_t i = 0; i < v->count; i++)
        if (strcmp(v->keys[i], key) == 0) return v->items[i];
    return NULL;
}

const char *td_json_str(const td_json_val *v, const char *key, const char *def) {
    const td_json_val *m = td_json_get(v, key);
    return (m && m->type == TD_JSON_STRING && m->str) ? m->str : def;
}

double td_json_num(const td_json_val *v, const char *key, double def) {
    const td_json_val *m = td_json_get(v, key);
    return (m && m->type == TD_JSON_NUMBER) ? m->num : def;
}

int td_json_int(const td_json_val *v, const char *key, int def) {
    const td_json_val *m = td_json_get(v, key);
    if (!m || m->type != TD_JSON_NUMBER) return def;
    if (m->num < -2147483000.0 || m->num > 2147483000.0) return def;
    return (int)m->num;
}

bool td_json_bool(const td_json_val *v, const char *key, bool def) {
    const td_json_val *m = td_json_get(v, key);
    return (m && m->type == TD_JSON_BOOL) ? (m->num != 0) : def;
}

// --- string builder ---

void td_sb_init(td_sb *sb) { sb->buf = NULL; sb->len = 0; sb->cap = 0; }

void td_sb_free(td_sb *sb) {
    free(sb->buf);
    sb->buf = NULL;
    sb->len = 0;
    sb->cap = 0;
}

static bool sb_reserve(td_sb *sb, size_t extra) {
    if (sb->len + extra + 1 <= sb->cap) return true;
    size_t nc = sb->cap ? sb->cap * 2 : 64;
    while (nc < sb->len + extra + 1) nc *= 2;
    char *nb = realloc(sb->buf, nc);
    if (!nb) return false;
    sb->buf = nb;
    sb->cap = nc;
    return true;
}

bool td_sb_puts(td_sb *sb, const char *s) {
    size_t n = strlen(s);
    if (!sb_reserve(sb, n)) return false;
    memcpy(sb->buf + sb->len, s, n);
    sb->len += n;
    sb->buf[sb->len] = '\0';
    return true;
}

bool td_sb_putc(td_sb *sb, char c) {
    if (!sb_reserve(sb, 1)) return false;
    sb->buf[sb->len++] = c;
    sb->buf[sb->len] = '\0';
    return true;
}

bool td_sb_printf(td_sb *sb, const char *fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    va_list ap2;
    va_copy(ap2, ap);
    int need = vsnprintf(NULL, 0, fmt, ap);
    va_end(ap);
    if (need < 0) {
        va_end(ap2);
        return false;
    }
    if (!sb_reserve(sb, (size_t)need)) {
        va_end(ap2);
        return false;
    }
    vsnprintf(sb->buf + sb->len, (size_t)need + 1, fmt, ap2);
    va_end(ap2);
    sb->len += (size_t)need;
    return true;
}

bool td_sb_put_num(td_sb *sb, double n) {
    if (!isfinite(n)) return false;
    return td_sb_printf(sb, "%.10g", n);
}

bool td_sb_put_json_str(td_sb *sb, const char *s) {
    if (!td_sb_putc(sb, '"')) return false;
    for (const unsigned char *p = (const unsigned char *)s; *p; p++) {
        switch (*p) {
        case '"': if (!td_sb_puts(sb, "\\\"")) return false; break;
        case '\\': if (!td_sb_puts(sb, "\\\\")) return false; break;
        case '\b': if (!td_sb_puts(sb, "\\b")) return false; break;
        case '\f': if (!td_sb_puts(sb, "\\f")) return false; break;
        case '\n': if (!td_sb_puts(sb, "\\n")) return false; break;
        case '\r': if (!td_sb_puts(sb, "\\r")) return false; break;
        case '\t': if (!td_sb_puts(sb, "\\t")) return false; break;
        default:
            if (*p < 0x20) {
                if (!td_sb_printf(sb, "\\u%04x", *p)) return false;
            } else {
                if (!td_sb_putc(sb, (char)*p)) return false;
            }
        }
    }
    return td_sb_putc(sb, '"');
}
