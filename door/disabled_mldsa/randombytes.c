#include <stdint.h>
#include <stddef.h>
#include <string.h>
#include <bl_sec.h>

#include "randombytes.h"

int randombytes(uint8_t *out, size_t outlen)
{
    if (!out) return -1;

    while (outlen > 0) {
        uint32_t r = bl_sec_get_random_word();  /* NO ARGUMENTS */

        size_t n = (outlen < sizeof(r)) ? outlen : sizeof(r);
        memcpy(out, &r, n);

        out += n;
        outlen -= n;
    }
    return 0;
}

int PQCLEAN_randombytes(uint8_t *out, size_t outlen)
{
    return randombytes(out, outlen);
}
