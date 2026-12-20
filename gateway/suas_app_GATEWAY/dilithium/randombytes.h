#ifndef RANDOMBYTES_H
#define RANDOMBYTES_H

#include <stddef.h>
#include <stdint.h>

/* PQClean expects randombytes() to return int in many builds */
int PQCLEAN_randombytes(uint8_t *out, size_t outlen);
int randombytes(uint8_t *out, size_t outlen);

#endif
