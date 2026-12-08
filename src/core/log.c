// core/log.c — minimal logging implementation
#include "core/log.h"

#include <stdarg.h>
#include <stdio.h>
#include <string.h>

static td_log_level g_level = TD_LOG_INFO;

void td_log_set_level(td_log_level level) { g_level = level; }

static const char *level_name(td_log_level level) {
    switch (level) {
    case TD_LOG_DEBUG: return "debug";
    case TD_LOG_INFO:  return "info";
    case TD_LOG_WARN:  return "warn";
    default:           return "error";
    }
}

void td_logf(td_log_level level, const char *file, int line, const char *fmt, ...) {
    if (level < g_level) return;

    // Trim a "src/"-relative path down to "module/file.c".
    const char *slash = strrchr(file, '/');
    char where[128];
    if (slash) {
        const char *prev = file;
        const char *scan = file;
        while ((scan = strchr(scan, '/')) != NULL) {
            prev = scan;
            scan++;
        }
        // prev points at the last '/'; look for the one before it too
        const char *prev2 = file;
        for (const char *p = file; p < prev; p++)
            if (*p == '/') prev2 = p;
        if (prev2 != file) {
            snprintf(where, sizeof where, "%s", prev2 + 1);
        } else {
            snprintf(where, sizeof where, "%s", file);
        }
        (void)slash;
    } else {
        snprintf(where, sizeof where, "%s", file);
    }

    va_list ap;
    va_start(ap, fmt);
    fprintf(stderr, "[tempo-drift %s] %s:%d: ", level_name(level), where, line);
    vfprintf(stderr, fmt, ap);
    fputc('\n', stderr);
    va_end(ap);
    fflush(stderr);
}
