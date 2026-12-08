// core/log.h — minimal logging with levels
#ifndef TD_LOG_H
#define TD_LOG_H

typedef enum {
    TD_LOG_DEBUG,
    TD_LOG_INFO,
    TD_LOG_WARN,
    TD_LOG_ERROR,
} td_log_level;

void td_log_set_level(td_log_level level);
void td_logf(td_log_level level, const char *file, int line, const char *fmt, ...)
    __attribute__((format(printf, 4, 5)));

#define TD_LOG(lvl, ...) td_logf((lvl), __FILE__, __LINE__, __VA_ARGS__)
#define TD_DEBUG(...)    TD_LOG(TD_LOG_DEBUG, __VA_ARGS__)
#define TD_INFO(...)     TD_LOG(TD_LOG_INFO, __VA_ARGS__)
#define TD_WARN(...)     TD_LOG(TD_LOG_WARN, __VA_ARGS__)
#define TD_ERROR(...)    TD_LOG(TD_LOG_ERROR, __VA_ARGS__)

#endif // TD_LOG_H
