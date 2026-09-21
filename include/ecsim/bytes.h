#ifndef ECSIM_BYTES_H
#define ECSIM_BYTES_H
#include <stdint.h>
static inline void le16w(uint8_t *p, uint16_t v)
{ p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8); }
static inline uint16_t le16r(const uint8_t *p)
{ return (uint16_t)p[0] | ((uint16_t)p[1] << 8); }
#endif
