#include "randombytes.h"
#include <bl_sec.h>
#include <stdint.h>

int PQCLEAN_randombytes(uint8_t *out, size_t outlen)
{
    size_t i = 0;

    while (i < outlen) {
        uint32_t r = bl_sec_get_random_word();   // ✅ correct for your SDK

        size_t rem = outlen - i;
        size_t take = (rem >= 4) ? 4 : rem;

        out[i + 0] = (uint8_t)(r);
        if (take > 1) out[i + 1] = (uint8_t)(r >> 8);
        if (take > 2) out[i + 2] = (uint8_t)(r >> 16);
        if (take > 3) out[i + 3] = (uint8_t)(r >> 24);

        i += take;
    }

    return 0;
}

int randombytes(uint8_t *out, size_t outlen)
{
    return PQCLEAN_randombytes(out, outlen);
}
