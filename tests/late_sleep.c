// Makes the Linux build sleep as late as an iPhone does, to test the frame pacing:
//   clang++-20 -x c -shared -fPIC -O2 -o local/late_sleep.so tests/late_sleep.c -ldl
//   LAUNCH="env LD_PRELOAD=/work/late_sleep.so" linux-app/run.sh ...
//
// Apple's published kernel source (osfmk/arm/arm_timer.c, osfmk/kern/timer_call.c) lets the timer of
// a normal thread run late by a part of its length: a quarter and at most 5 ms in the class of
// user-initiated work. Here every sleep and every timed wait that times out gets LATE_PERCENT percent
// of that allowance (100 when not set). LATE_EXTRA_US is added on top.
#define _GNU_SOURCE
#include <dlfcn.h>
#include <pthread.h>
#include <stdlib.h>
#include <time.h>

static long long percent = -1, extra;

static long long late(long long ns) {
  if (percent < 0) {
    const char* p = getenv("LATE_PERCENT");
    const char* e = getenv("LATE_EXTRA_US");
    extra = e ? atoll(e) * 1000 : 0;
    percent = p ? atoll(p) : 100;
  }
  if (ns <= 0) return 0;
  long long allowed = ns / 4;
  if (allowed > 5000000) allowed = 5000000;
  return allowed * percent / 100 + extra;
}

static struct timespec add(struct timespec t, long long ns) {
  ns += t.tv_nsec;
  t.tv_sec += ns / 1000000000;
  t.tv_nsec = ns % 1000000000;
  return t;
}

int nanosleep(const struct timespec* wanted, struct timespec* left) {
  static int (*real)(const struct timespec*, struct timespec*);
  if (!real) real = dlsym(RTLD_NEXT, "nanosleep");
  const struct timespec longer = add(*wanted, late(wanted->tv_sec * 1000000000LL + wanted->tv_nsec));
  return real(&longer, left);
}

int pthread_cond_clockwait(pthread_cond_t* cond, pthread_mutex_t* mutex, clockid_t clock, const struct timespec* until) {
  static int (*real)(pthread_cond_t*, pthread_mutex_t*, clockid_t, const struct timespec*);
  if (!real) real = dlsym(RTLD_NEXT, "pthread_cond_clockwait");
  struct timespec now;
  clock_gettime(clock, &now);
  const struct timespec longer = add(*until, late((until->tv_sec - now.tv_sec) * 1000000000LL + until->tv_nsec - now.tv_nsec));
  return real(cond, mutex, clock, &longer);
}
