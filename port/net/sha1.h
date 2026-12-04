#ifndef NET_SHA1_H
#define NET_SHA1_H

#include <stddef.h>
#include <stdint.h>

void net_sha1(const void *data, size_t n, uint8_t out[20]);
void net_sha1_hex(const uint8_t d[20], char out[41]);

#endif
