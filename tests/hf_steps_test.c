/* The queue of step counts between the game's thread and the renderer's
 * (src/hifps.c): draws that failed, tries again, old entries, both at once. */
#include <pthread.h>
#include <stdio.h>
#include <time.h>
#include <unistd.h>
#include "platform/win32_compat.h"

void ssxot_HfStep(void);
void ssxot_HfPresent(void);
void ssxot_HfPresentUndo(void);
double ssxot_HfFrameSteps(void);

DWORD GetTickCount(void) { return 0; }
LONG InterlockedIncrement(volatile LONG *v) { return __atomic_add_fetch(v, 1, __ATOMIC_SEQ_CST); }
BOOL QueryPerformanceFrequency(LARGE_INTEGER *f) { f->QuadPart = 1000000000; return 1; }
BOOL QueryPerformanceCounter(LARGE_INTEGER *c)
{
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    c->QuadPart = t.tv_sec * 1000000000ll + t.tv_nsec;
    return 1;
}

static int fails;
#define CHECK(c) do { if (!(c)) { printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #c); fails++; } } while (0)

static volatile int s_over;
static int s_back, s_taken;

static void *renderer(void *arg)
{
    double last = 0.0;
    (void)arg;
    while (!__atomic_load_n(&s_over, __ATOMIC_ACQUIRE)) {
        double s = ssxot_HfFrameSteps();
        if (s > 0.0) {
            s_taken++;
            s_back += s < last;
            last = s;
        }
    }
    return NULL;
}

int main(void)
{
    pthread_t t;
    int i;
    CHECK(ssxot_HfFrameSteps() == 0.0);         /* nothing there: unknown */
    ssxot_HfPresent();
    CHECK(ssxot_HfFrameSteps() == 1.0);
    ssxot_HfStep();                             /* not drawn, a step later drawn after all */
    ssxot_HfPresent(); ssxot_HfPresentUndo();
    ssxot_HfStep();
    ssxot_HfPresent();
    CHECK(ssxot_HfFrameSteps() == 3.0);
    CHECK(ssxot_HfFrameSteps() == 0.0);
    ssxot_HfPresent(); ssxot_HfPresentUndo(); ssxot_HfPresentUndo();
    CHECK(ssxot_HfFrameSteps() == 0.0);
    ssxot_HfPresent();                          /* the renderer was first: nothing to take out */
    CHECK(ssxot_HfFrameSteps() == 3.0);
    ssxot_HfStep();
    ssxot_HfPresentUndo();
    ssxot_HfPresent();
    CHECK(ssxot_HfFrameSteps() == 4.0);
    for (i = 0; i < 40; i++) {                  /* nobody takes them: full, and then the last ones don't undo others */
        ssxot_HfPresent();
        if (i >= 16) ssxot_HfPresentUndo();
    }
    usleep(250 * 1000);
    ssxot_HfStep();
    CHECK(ssxot_HfFrameSteps() == 4.0);         /* only the newest of the old ones is left */
    CHECK(ssxot_HfFrameSteps() == 0.0);
    pthread_create(&t, NULL, renderer, NULL);
    for (i = 0; i < 200000; i++) {
        ssxot_HfStep();
        ssxot_HfPresent();
        if (i % 3 == 0) ssxot_HfPresentUndo();
    }
    __atomic_store_n(&s_over, 1, __ATOMIC_RELEASE);
    pthread_join(t, NULL);
    CHECK(s_taken > 0 && !s_back);
    if (!fails)
        printf("hf_steps: all checks passed\n");
    return fails != 0;
}
