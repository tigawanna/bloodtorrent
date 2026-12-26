// Shared between the Apple (cast_tls.c) and Linux (cast_linux.c) Cast discovery backends.
#ifndef CAST_DISC_H
#define CAST_DISC_H

#include <stdint.h>

#define MAX_CAST_DEVS 16

typedef struct {
    char instance[160];
    char domain[96];
    char host[192];
    char id[96];
    char name[128];
    char model[128];
    char status[192];
    char ip[64];
    uint16_t port;
    uint32_t if_idx;
    int busy;
    int resolved;
    int got_ip;
} CastDiscDev;

typedef struct {
    CastDiscDev devs[MAX_CAST_DEVS];
    int count;
} CastDiscCtx;

// Platform backend: browse `_googlecast._tcp.local.` and resolve every device found into `ctx`.
void cast_browse_devices(CastDiscCtx *ctx, int32_t timeout_ms);

#endif
