#ifndef ECSIM_BYTES_H
#define ECSIM_BYTES_H
#include <stdint.h>
static inline void
le16w (uint8_t *p, uint16_t v)
{
  p[0] = (uint8_t)v;
  p[1] = (uint8_t)(v >> 8);
}
static inline uint16_t
le16r (const uint8_t *p)
{
  return (uint16_t)p[0] | ((uint16_t)p[1] << 8);
}
static inline uint32_t
le32r (const uint8_t *p)
{
  return (uint32_t)le16r (p) | ((uint32_t)le16r (p + 2) << 16);
}
static inline void
le32w (uint8_t *p, uint32_t v)
{
  le16w (p, (uint16_t)v);
  le16w (p + 2, (uint16_t)(v >> 16));
}
static inline uint64_t
le64r (const uint8_t *p)
{
  return (uint64_t)le32r (p) | ((uint64_t)le32r (p + 4) << 32);
}
static inline void
le64w (uint8_t *p, uint64_t v)
{
  le32w (p, (uint32_t)v);
  le32w (p + 4, (uint32_t)(v >> 32));
}
#endif
