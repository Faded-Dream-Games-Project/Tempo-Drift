// tests/test_framework.h — tiny assertion helpers; each suite file keeps its
// own counters and returns the number of failures.
#ifndef TD_TEST_FRAMEWORK_H
#define TD_TEST_FRAMEWORK_H

#include <math.h>
#include <stdio.h>
#include <string.h>

static int td_tf_checks = 0;

#define TD_CHECK(cond)                                                        \
    do {                                                                      \
        td_tf_checks++;                                                       \
        if (!(cond)) {                                                        \
            printf("  FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);           \
            return 1;                                                         \
        }                                                                     \
    } while (0)

#define TD_CHECK_MSG(cond, ...)                                               \
    do {                                                                      \
        td_tf_checks++;                                                       \
        if (!(cond)) {                                                        \
            printf("  FAIL %s:%d: ", __FILE__, __LINE__);                      \
            printf(__VA_ARGS__);                                              \
            printf("\n");                                                     \
            return 1;                                                         \
        }                                                                     \
    } while (0)

#define TD_CHECK_STR_EQ(a, b)                                                 \
    do {                                                                      \
        td_tf_checks++;                                                       \
        if (strcmp((a), (b)) != 0) {                                           \
            printf("  FAIL %s:%d: \"%s\" != \"%s\"\n", __FILE__, __LINE__,     \
                   (const char *)(a), (const char *)(b));                     \
            return 1;                                                         \
        }                                                                     \
    } while (0)

#define TD_CHECK_NEAR(a, b, eps)                                              \
    do {                                                                      \
        td_tf_checks++;                                                       \
        double td_d_ = (double)(a) - (double)(b);                              \
        if (td_d_ < 0) td_d_ = -td_d_;                                         \
        if (td_d_ > (double)(eps)) {                                           \
            printf("  FAIL %s:%d: %g != %g (eps %g)\n", __FILE__, __LINE__,    \
                   (double)(a), (double)(b), (double)(eps));                  \
            return 1;                                                         \
        }                                                                     \
    } while (0)

#define TD_FAIL(...)                                                          \
    do {                                                                      \
        td_tf_checks++;                                                       \
        printf("  FAIL %s:%d: ", __FILE__, __LINE__);                          \
        printf(__VA_ARGS__);                                                  \
        printf("\n");                                                         \
        return 1;                                                             \
    } while (0)

#endif // TD_TEST_FRAMEWORK_H
