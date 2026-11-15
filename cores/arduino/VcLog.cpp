#include "VcLog.h"
#include <stddef.h>

static VcLogFn s_fn  = nullptr;
static void   *s_ctx = nullptr;
static int     s_max = VC_LOG_INFO;

void vcSetLogger(VcLogFn fn, void *ctx, int maxLevel) {
    s_fn = fn;
    s_ctx = ctx;
    s_max = maxLevel;
}

void vcLog(int level, const char *text) {
    if (!s_fn || level > s_max) return;
    s_fn(s_ctx, level, text);
}

void vcLogHex(int level, const char *label, uint32_t value) {
    if (!s_fn || level > s_max) return;

    char buf[96];
    size_t n = 0;
    while (label[n] && n < sizeof(buf) - 11) {
        buf[n] = label[n];
        n++;
    }
    static const char digits[] = "0123456789ABCDEF";
    buf[n++] = '0';
    buf[n++] = 'x';
    for (int shift = 28; shift >= 0; shift -= 4) {
        buf[n++] = digits[(value >> shift) & 0xF];
    }
    buf[n] = 0;
    s_fn(s_ctx, level, buf);
}
