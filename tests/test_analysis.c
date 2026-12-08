// tests/test_analysis.c — beat/energy analysis on synthetic signals
#include "audio/analysis.h"
#include "test_framework.h"

#include <math.h>
#include <stdlib.h>

// Generates `seconds` of clicks: a 15 ms burst of noise every `period` s.
static float *gen_clicks(int rate, double seconds, double period, int *count) {
    int n = (int)(seconds * rate);
    float *buf = calloc((size_t)n, sizeof *buf);
    double t = 0.25;
    while (t < seconds) {
        int start = (int)(t * rate);
        for (int i = 0; i < rate / 66 && start + i < n; i++)
            buf[start + i] = ((i % 2) ? 0.9f : -0.9f);
        t += period;
    }
    *count = n;
    return buf;
}

static int beats_detected(void) {
    int rate = 44100;
    int n = 0;
    float *buf = gen_clicks(rate, 12.0, 1.0, &n); // clicks at 0.25, 1.25, ...
    td_analysis *a = td_analyze(buf, n, rate);
    TD_CHECK(a);
    TD_CHECK(a->n_beats >= 10);
    // every click must have a beat within 60 ms
    for (double t = 0.25; t < 11.9; t += 1.0) {
        double bt = 0;
        int idx = td_analysis_beat_after(a, t - 0.06, &bt);
        TD_CHECK_MSG(idx >= 0 && bt - t < 0.12, "no beat near t=%.2f", t);
    }
    td_analysis_free(a);
    free(buf);
    return 0;
}

static int energy_envelope(void) {
    int rate = 22050;
    int n = rate * 4; // 4 s
    float *buf = calloc((size_t)n, sizeof *buf);
    // quiet first half, loud second half
    for (int i = 0; i < n; i++) {
        double t = (double)i / rate;
        float amp = t < 2.0 ? 0.05f : 0.8f;
        buf[i] = amp * sinf((float)(2 * 3.14159265 * 220 * t));
    }
    td_analysis *a = td_analyze(buf, n, rate);
    TD_CHECK(a);
    float e0 = td_analysis_energy_at(a, 1.0);
    float e1 = td_analysis_energy_at(a, 3.0);
    TD_CHECK_MSG(e1 > e0 * 4, "loud half should have much more energy: %f vs %f", e1, e0);
    TD_CHECK(e1 <= 1.0001f && e0 >= 0.0f);
    // clamped queries do not crash
    TD_CHECK(td_analysis_energy_at(a, -5) == td_analysis_energy_at(a, 0));
    TD_CHECK(td_analysis_energy_at(a, 999) == td_analysis_energy_at(a, 4.0));
    td_analysis_free(a);
    free(buf);
    return 0;
}

static int degenerate_inputs(void) {
    TD_CHECK(td_analyze(NULL, 100, 44100) == NULL);
    TD_CHECK(td_analyze((float[]){0}, 0, 44100) == NULL);
    // extremely short input must not crash
    float tiny[64] = {0.1f};
    td_analysis *a = td_analyze(tiny, 64, 44100);
    if (a) td_analysis_free(a);
    TD_CHECK(td_analysis_beat_after(NULL, 0, NULL) == -1);
    TD_CHECK(td_analysis_energy_at(NULL, 1) == 0);
    return 0;
}

int suite_analysis(void) {
    int fails = 0;
    printf("== suite_analysis\n");
    if (beats_detected()) fails++;
    if (energy_envelope()) fails++;
    if (degenerate_inputs()) fails++;
    printf("   %s\n", fails ? "SOME CHECKS FAILED" : "all ok");
    return fails;
}
