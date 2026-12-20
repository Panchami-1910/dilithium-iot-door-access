#ifndef FIPS202_H
#define FIPS202_H

#include <stdint.h>
#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

/* SHAKE rates (bytes) */
#define SHAKE128_RATE 168
#define SHAKE256_RATE 136

/* PQClean uses these context names in some variants */
typedef struct {
    uint64_t s[25];
    unsigned int pos;
} shake128incctx;

typedef struct {
    uint64_t s[25];
    unsigned int pos;
} shake256incctx;

/* Some code expects shake128ctx / shake256ctx (alias them) */
typedef shake128incctx shake128ctx;
typedef shake256incctx shake256ctx;

/* One-shot */
void shake128(uint8_t *out, size_t outlen, const uint8_t *in, size_t inlen);
void shake256(uint8_t *out, size_t outlen, const uint8_t *in, size_t inlen);

/* Incremental API (PQClean style) */
void shake128_inc_init(shake128incctx *state);
void shake128_inc_absorb(shake128incctx *state, const uint8_t *in, size_t inlen);
void shake128_inc_finalize(shake128incctx *state);
void shake128_inc_squeeze(uint8_t *out, size_t outlen, shake128incctx *state);
void shake128_inc_ctx_release(shake128incctx *state);
void shake128_inc_ctx_clone(shake128incctx *dest, const shake128incctx *src);

void shake256_inc_init(shake256incctx *state);
void shake256_inc_absorb(shake256incctx *state, const uint8_t *in, size_t inlen);
void shake256_inc_finalize(shake256incctx *state);
void shake256_inc_squeeze(uint8_t *out, size_t outlen, shake256incctx *state);
void shake256_inc_ctx_release(shake256incctx *state);
void shake256_inc_ctx_clone(shake256incctx *dest, const shake256incctx *src);

#ifdef __cplusplus
}
#endif

#endif
