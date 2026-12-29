/* Tiny freestanding C runtime for the W3 port. */
#include "amiga.h"
#include "minilib.h"

struct Library *DOSBase, *GfxBase, *IntuitionBase, *CyberGfxBase, *P96Base, *AHIBase, *LowLevelBase, *AmiGUSBase, *TimerBase, *IconBase;

void *memcpy(void *d, const void *s, unsigned long n)
{
    unsigned char *dp = d; const unsigned char *sp = s;
    if ((((unsigned long)dp | (unsigned long)sp) & 3) == 0) {
        unsigned long *dl = (unsigned long *)dp; const unsigned long *sl = (const unsigned long *)sp;
        while (n >= 16) { dl[0] = sl[0]; dl[1] = sl[1]; dl[2] = sl[2]; dl[3] = sl[3]; dl += 4; sl += 4; n -= 16; }
        while (n >= 4) { *dl++ = *sl++; n -= 4; }
        dp = (unsigned char *)dl; sp = (const unsigned char *)sl;
    }
    while (n--) *dp++ = *sp++;
    return d;
}

void *memmove(void *d, const void *s, unsigned long n)
{
    unsigned char *dp = d; const unsigned char *sp = s;
    if (dp <= sp || dp >= sp + n) return memcpy(d, s, n);
    dp += n; sp += n;
    while (n--) *--dp = *--sp;
    return d;
}

void *memset(void *d, int c, unsigned long n)
{
    unsigned char *dp = d;
    unsigned long v = (unsigned char)c; v |= v << 8; v |= v << 16;
    while (n && ((unsigned long)dp & 3)) { *dp++ = c; n--; }
    unsigned long *dl = (unsigned long *)dp;
    while (n >= 16) { dl[0] = v; dl[1] = v; dl[2] = v; dl[3] = v; dl += 4; n -= 16; }
    while (n >= 4) { *dl++ = v; n -= 4; }
    dp = (unsigned char *)dl;
    while (n--) *dp++ = c;
    return d;
}

int memcmp(const void *a, const void *b, unsigned long n)
{
    const unsigned char *x = a, *y = b;
    while (n--) { if (*x != *y) return *x - *y; x++; y++; }
    return 0;
}

unsigned long strlen(const char *s) { const char *p = s; while (*p) p++; return p - s; }
int strcmp(const char *a, const char *b) { while (*a && *a == *b) { a++; b++; } return (unsigned char)*a - (unsigned char)*b; }

int stricmp(const char *a, const char *b)
{
    for (;; a++, b++) {
        int x = *a, y = *b;
        if (x >= 'A' && x <= 'Z') x += 32;
        if (y >= 'A' && y <= 'Z') y += 32;
        if (x != y || !x) return x - y;
    }
}

/* --- heap: everything comes from AllocVec and is freed at exit --------- */
struct memhdr { struct memhdr *next; };
static struct memhdr *allocs;

unsigned long xalloc_total;
void *xalloc(unsigned long n, unsigned long flags)
{
    xalloc_total += n;
    struct memhdr *h = AllocVec(n + 8, flags | MEMF_CLEAR);
    if (!h) fatal("out of memory");
    h->next = allocs; allocs = h;
    return (char *)h + 8;
}

void xfree(void *p)
{
    struct memhdr **l = &allocs, *h = (struct memhdr *)((char *)p - 8);
    while (*l && *l != h) l = &(*l)->next;
    if (*l) { *l = h->next; FreeVec(h); }
}

void xfree_all(void)
{
    while (allocs) { struct memhdr *n = allocs->next; FreeVec(allocs); allocs = n; }
}

/* --- minimal printf to stdout ----------------------------------------- */
static void outs(char **p, char *end, const char *s) { while (*s && *p < end) *(*p)++ = *s++; }

int vsnprintf_(char *buf, int size, const char *fmt, va_list ap)
{
    char *p = buf, *end = buf + size - 1;
    char tmp[16];
    for (; *fmt; fmt++) {
        if (*fmt != '%') { if (p < end) *p++ = *fmt; continue; }
        fmt++;
        int width = 0, zero = 0;
        if (*fmt == '0') { zero = 1; fmt++; }
        while (*fmt >= '0' && *fmt <= '9') width = width * 10 + (*fmt++ - '0');
        if (*fmt == 'l') fmt++;
        char *t = tmp + sizeof tmp; *--t = 0;
        unsigned long v; int neg = 0;
        switch (*fmt) {
        case 's': outs(&p, end, va_arg(ap, const char *)); continue;
        case 'c': if (p < end) *p++ = (char)va_arg(ap, int); continue;
        case 'd': { long s = va_arg(ap, long); if (s < 0) { neg = 1; v = -s; } else v = s;
                    do { *--t = '0' + v % 10; v /= 10; } while (v); break; }
        case 'u': v = va_arg(ap, unsigned long); do { *--t = '0' + v % 10; v /= 10; } while (v); break;
        case 'x': case 'p': v = va_arg(ap, unsigned long);
                  do { *--t = "0123456789abcdef"[v & 15]; v >>= 4; } while (v); break;
        default: if (p < end) *p++ = *fmt; continue;
        }
        int len = (tmp + sizeof tmp - 1) - t + neg;
        if (neg && zero && p < end) *p++ = '-';
        while (len < width && p < end) { *p++ = zero ? '0' : ' '; len++; }
        if (neg && !zero && p < end) *p++ = '-';
        outs(&p, end, t);
    }
    *p = 0;
    return p - buf;
}

int snprintf_(char *buf, int size, const char *fmt, ...)
{
    va_list ap; va_start(ap, fmt);
    int n = vsnprintf_(buf, size, fmt, ap);
    va_end(ap);
    return n;
}

void printf_(const char *fmt, ...)
{
    char buf[256];
    va_list ap; va_start(ap, fmt);
    int n = vsnprintf_(buf, sizeof buf, fmt, ap);
    va_end(ap);
    if (DOSBase && Output()) Write(Output(), buf, n);
}

static void (*cleanup_hook)(void);
void set_cleanup(void (*fn)(void)) { cleanup_hook = fn; }

void fatal(const char *msg)
{
    if (cleanup_hook) { void (*f)(void) = cleanup_hook; cleanup_hook = 0; f(); }
    printf_("W3Bench: %s\n", msg);
    xfree_all();
    amiga_exit(20);
}

#ifdef DEMO_TEST
static char dbgbuf[65536];
static int dbglen;
void dbg(const char *fmt, ...)
{
    char buf[200];
    va_list ap; va_start(ap, fmt);
    int n = vsnprintf_(buf, sizeof buf, fmt, ap);
    va_end(ap);
    if (dbglen + n > (int)sizeof dbgbuf) dbglen = 0;     /* ring-ish: keep the tail */
    memcpy(dbgbuf + dbglen, buf, n);
    dbglen += n;
}
void dbg_close(void)
{
    BPTR f = Open("PROGDIR:debug.log", 1006);
    if (f) { Write(f, dbgbuf, dbglen); Close(f); }
}
#endif
