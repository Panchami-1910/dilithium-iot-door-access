#ifndef RANDOMBYTES_H
#define RANDOMBYTES_H

#include <stddef.h>
#include <stdint.h>

/* Keep both names to satisfy PQClean builds */
int randombytes(uint8_t *out, size_t outlen);
int PQCLEAN_randombytes(uint8_t *out, size_t outlen);

#endif
