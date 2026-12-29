#ifndef MINILIB_H
#define MINILIB_H
#include <stdarg.h>

void *memcpy(void *d, const void *s, unsigned long n);
void *memmove(void *d, const void *s, unsigned long n);
void *memset(void *d, int c, unsigned long n);
int memcmp(const void *a, const void *b, unsigned long n);
unsigned long strlen(const char *s);
int strcmp(const char *a, const char *b);
int stricmp(const char *a, const char *b);

void *xalloc(unsigned long n, unsigned long flags);   /* zeroed, never fails */
void xfree(void *p);
void xfree_all(void);

int vsnprintf_(char *buf, int size, const char *fmt, va_list ap);
int snprintf_(char *buf, int size, const char *fmt, ...);
void printf_(const char *fmt, ...);
void fatal(const char *msg) __attribute__((noreturn));
void set_cleanup(void (*fn)(void));
void amiga_exit(int code) __attribute__((noreturn));

#ifdef DEMO_TEST
void dbg(const char *fmt, ...);
void dbg_close(void);
#define DBG(...) dbg(__VA_ARGS__)
#else
#define DBG(...)
#endif
#endif
