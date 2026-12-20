#include "fips202.h"
#include <string.h>

/* Tiny Keccak-f[1600] permutation */
static inline uint64_t rol64(uint64_t x, unsigned int y) {
    return (x << y) | (x >> (64 - y));
}

static const uint64_t RC[24] = {
    0x0000000000000001ULL, 0x0000000000008082ULL,
    0x800000000000808aULL, 0x8000000080008000ULL,
    0x000000000000808bULL, 0x0000000080000001ULL,
    0x8000000080008081ULL, 0x8000000000008009ULL,
    0x000000000000008aULL, 0x0000000000000088ULL,
    0x0000000080008009ULL, 0x000000008000000aULL,
    0x000000008000808bULL, 0x800000000000008bULL,
    0x8000000000008089ULL, 0x8000000000008003ULL,
    0x8000000000008002ULL, 0x8000000000000080ULL,
    0x000000000000800aULL, 0x800000008000000aULL,
    0x8000000080008081ULL, 0x8000000000008080ULL,
    0x0000000080000001ULL, 0x8000000080008008ULL
};

static const unsigned int R[5][5] = {
    {  0, 36,  3, 41, 18},
    {  1, 44, 10, 45,  2},
    { 62,  6, 43, 15, 61},
    { 28, 55, 25, 21, 56},
    { 27, 20, 39,  8, 14}
};

static void keccakf1600(uint64_t st[25]) {
    for (int round = 0; round < 24; round++) {
        uint64_t C[5], D[5], B[25];

        /* Theta */
        for (int x = 0; x < 5; x++) {
            C[x] = st[x] ^ st[x + 5] ^ st[x + 10] ^ st[x + 15] ^ st[x + 20];
        }
        for (int x = 0; x < 5; x++) {
            D[x] = C[(x + 4) % 5] ^ rol64(C[(x + 1) % 5], 1);
        }
        for (int x = 0; x < 5; x++) {
            for (int y = 0; y < 5; y++) {
                st[x + 5*y] ^= D[x];
            }
        }

        /* Rho + Pi */
        for (int x = 0; x < 5; x++) {
            for (int y = 0; y < 5; y++) {
                int nx = y;
                int ny = (2*x + 3*y) % 5;
                B[nx + 5*ny] = rol64(st[x + 5*y], R[x][y]);
            }
        }

        /* Chi */
        for (int y = 0; y < 5; y++) {
            for (int x = 0; x < 5; x++) {
                st[x + 5*y] = B[x + 5*y] ^ ((~B[((x+1)%5) + 5*y]) & B[((x+2)%5) + 5*y]);
            }
        }

        /* Iota */
        st[0] ^= RC[round];
    }
}

/* Absorb/squeeze helpers */
static void keccak_absorb(uint64_t s[25], unsigned int rate, const uint8_t *m, size_t mlen, uint8_t p) {
    memset(s, 0, 25 * sizeof(uint64_t));

    while (mlen >= rate) {
        for (unsigned int i = 0; i < rate / 8; i++) {
            uint64_t t = 0;
            for (int b = 0; b < 8; b++) t |= ((uint64_t)m[i*8 + b]) << (8*b);
            s[i] ^= t;
        }
        keccakf1600(s);
        m += rate;
        mlen -= rate;
    }

    uint8_t t[200];
    memset(t, 0, rate);
    memcpy(t, m, mlen);
    t[mlen] = p;
    t[rate - 1] |= 0x80;

    for (unsigned int i = 0; i < rate / 8; i++) {
        uint64_t u = 0;
        for (int b = 0; b < 8; b++) u |= ((uint64_t)t[i*8 + b]) << (8*b);
        s[i] ^= u;
    }
}

static void keccak_squeeze(uint8_t *out, size_t outlen, uint64_t s[25], unsigned int rate) {
    while (outlen > 0) {
        keccakf1600(s);
        size_t n = (outlen < rate) ? outlen : rate;
        for (size_t i = 0; i < n; i++) {
            out[i] = (uint8_t)((s[i/8] >> (8*(i%8))) & 0xFF);
        }
        out += n;
        outlen -= n;
    }
}

/* One-shot SHAKE */
void shake128(uint8_t *out, size_t outlen, const uint8_t *in, size_t inlen) {
    uint64_t s[25];
    keccak_absorb(s, SHAKE128_RATE, in, inlen, 0x1F);
    keccak_squeeze(out, outlen, s, SHAKE128_RATE);
}

void shake256(uint8_t *out, size_t outlen, const uint8_t *in, size_t inlen) {
    uint64_t s[25];
    keccak_absorb(s, SHAKE256_RATE, in, inlen, 0x1F);
    keccak_squeeze(out, outlen, s, SHAKE256_RATE);
}

/* Incremental API (simple wrapper) */
void shake128_inc_init(shake128incctx *state) { memset(state, 0, sizeof(*state)); }
void shake256_inc_init(shake256incctx *state) { memset(state, 0, sizeof(*state)); }

/* For simplicity, we buffer by “absorbing” into state using one-shot style.
   This is OK for Dilithium usage patterns in PQClean CLEAN. */
static void inc_absorb(uint64_t s[25], unsigned int rate, unsigned int *pos, const uint8_t *in, size_t inlen) {
    while (inlen--) {
        ((uint8_t*)s)[*pos] ^= *in++;
        (*pos)++;
        if (*pos == rate) {
            keccakf1600(s);
            *pos = 0;
        }
    }
}

static void inc_finalize(uint64_t s[25], unsigned int rate, unsigned int *pos) {
    ((uint8_t*)s)[*pos] ^= 0x1F;
    ((uint8_t*)s)[rate - 1] ^= 0x80;
    keccakf1600(s);
    *pos = 0;
}

static void inc_squeeze(uint8_t *out, size_t outlen, uint64_t s[25], unsigned int rate, unsigned int *pos) {
    while (outlen--) {
        if (*pos == rate) {
            keccakf1600(s);
            *pos = 0;
        }
        *out++ = ((uint8_t*)s)[(*pos)++];
    }
}

void shake128_inc_absorb(shake128incctx *state, const uint8_t *in, size_t inlen) {
    inc_absorb(state->s, SHAKE128_RATE, &state->pos, in, inlen);
}
void shake256_inc_absorb(shake256incctx *state, const uint8_t *in, size_t inlen) {
    inc_absorb(state->s, SHAKE256_RATE, &state->pos, in, inlen);
}

void shake128_inc_finalize(shake128incctx *state) { inc_finalize(state->s, SHAKE128_RATE, &state->pos); }
void shake256_inc_finalize(shake256incctx *state) { inc_finalize(state->s, SHAKE256_RATE, &state->pos); }

void shake128_inc_squeeze(uint8_t *out, size_t outlen, shake128incctx *state) {
    inc_squeeze(out, outlen, state->s, SHAKE128_RATE, &state->pos);
}
void shake256_inc_squeeze(uint8_t *out, size_t outlen, shake256incctx *state) {
    inc_squeeze(out, outlen, state->s, SHAKE256_RATE, &state->pos);
}

void shake128_inc_ctx_release(shake128incctx *state) { (void)state; }
void shake256_inc_ctx_release(shake256incctx *state) { (void)state; }

void shake128_inc_ctx_clone(shake128incctx *dest, const shake128incctx *src) { memcpy(dest, src, sizeof(*dest)); }
void shake256_inc_ctx_clone(shake256incctx *dest, const shake256incctx *src) { memcpy(dest, src, sizeof(*dest)); }
