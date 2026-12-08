// core/json.h — small hardened JSON parser + string builder
//
// Parsing rules beyond RFC 8259, for untrusted level files:
//   - nesting depth limited to 64
//   - total value count limited to 200000
//   - string values limited to 1 MiB each
//   - numbers must be finite (NaN/Infinity, over/underflow are rejected)
//   - trailing garbage after the top-level value is rejected
//   - duplicate keys: last one wins
#ifndef TD_JSON_H
#define TD_JSON_H

#include <stdbool.h>
#include <stddef.h>

typedef enum {
    TD_JSON_NULL,
    TD_JSON_BOOL,
    TD_JSON_NUMBER,
    TD_JSON_STRING,
    TD_JSON_ARRAY,
    TD_JSON_OBJECT,
} td_json_type;

typedef struct td_json_val td_json_val;
struct td_json_val {
    td_json_type type;
    // TD_JSON_BOOL / TD_JSON_NUMBER
    double num;
    // TD_JSON_STRING
    char *str;
    // TD_JSON_ARRAY / TD_JSON_OBJECT
    td_json_val **items; // object: parallel array of values
    char **keys;         // object only
    size_t count;
    size_t cap;
};

// Parses `len` bytes of JSON text. Returns NULL on failure and writes a
// human-readable message (with position) into err if errsz > 0.
td_json_val *td_json_parse(const char *text, size_t len, char *err, size_t errsz);
void td_json_free(td_json_val *v);

// Object member lookup (returns NULL if v is not an object or key is absent).
const td_json_val *td_json_get(const td_json_val *v, const char *key);

// Convenience accessors with defaults (work on objects only).
const char *td_json_str(const td_json_val *v, const char *key, const char *def);
double td_json_num(const td_json_val *v, const char *key, double def);
bool td_json_bool(const td_json_val *v, const char *key, bool def);
int td_json_int(const td_json_val *v, const char *key, int def);

// --- string builder (used for serializing) ---
typedef struct {
    char *buf;
    size_t len;
    size_t cap;
} td_sb; // note: also used to build other strings

void td_sb_init(td_sb *sb);
void td_sb_free(td_sb *sb);
bool td_sb_puts(td_sb *sb, const char *s);            // returns false on OOM
bool td_sb_putc(td_sb *sb, char c);
bool td_sb_printf(td_sb *sb, const char *fmt, ...)
    __attribute__((format(printf, 2, 3)));
// Appends `s` as a quoted JSON string (escaping as needed).
bool td_sb_put_json_str(td_sb *sb, const char *s);
// Appends a number in the shortest exact round-trip-ish form (%.17g trimmed).
bool td_sb_put_num(td_sb *sb, double n);

#endif // TD_JSON_H
