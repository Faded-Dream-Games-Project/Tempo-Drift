// tests/test_main.c — runs all pure-logic test suites (no raylib required)
#include <stdio.h>

int suite_core(void);
int suite_levels(void);
int suite_physics(void);
int suite_analysis(void);

int main(void) {
    int fails = 0;
    fails += suite_core();
    fails += suite_levels();
    fails += suite_physics();
    fails += suite_analysis();
    if (fails) {
        printf("\n%d test function(s) FAILED\n", fails);
        return 1;
    }
    printf("\nall tests passed\n");
    return 0;
}
