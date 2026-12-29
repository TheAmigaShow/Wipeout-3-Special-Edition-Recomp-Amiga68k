/* sampling profiler for the 68k test build under qemu */
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/time.h>
#include <ucontext.h>
#include <stdint.h>
extern uint32_t ps_vblanks; static uint32_t n, *hist; static void h(int s, siginfo_t *i, void *u) { ucontext_t *c = u; if (ps_vblanks >= 2300 && n < 4000000) hist[n++] = c->uc_mcontext.gregs[16]; }
static void done(void) { FILE *f = fopen(getenv("PROF"), "w"); uint32_t i; for (i = 0; i < n; i++) fprintf(f, "%08x\n", hist[i]); fclose(f); }
__attribute__((constructor)) static void go(void) { struct sigaction a; struct itimerval t = { { 0, 1000 }, { 0, 1000 } }; if (!getenv("PROF")) return; hist = malloc(16000000); memset(&a, 0, sizeof a); a.sa_sigaction = h; a.sa_flags = SA_SIGINFO | SA_RESTART; sigaction(SIGALRM, &a, 0); setitimer(ITIMER_REAL, &t, 0); atexit(done); }
