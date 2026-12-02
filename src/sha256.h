#ifndef LIRIC_SHA256_H
#define LIRIC_SHA256_H

#include <stddef.h>
#include <stdint.h>

#define LR_SHA256_DIGEST_LEN 32

void lr_sha256_oneshot(const void *data, size_t len,
                       uint8_t digest[LR_SHA256_DIGEST_LEN]);

#endif
