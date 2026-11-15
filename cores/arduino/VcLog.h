#ifndef VC_LOG_H
#define VC_LOG_H

#include <stdint.h>

// The library never prints on its own. Install a logger to see messages:
//   vcSetLogger(myFunction, nullptr, VC_LOG_INFO);

enum { VC_LOG_ERROR = 0, VC_LOG_INFO = 1, VC_LOG_DEBUG = 2 };

typedef void (*VcLogFn)(void *ctx, int level, const char *text);

void vcSetLogger(VcLogFn fn, void *ctx, int maxLevel = VC_LOG_INFO);
void vcLog(int level, const char *text);
void vcLogHex(int level, const char *label, uint32_t value);   // "label0x12345678"

#endif
