#include "ecsim/simulation.h"
#include "ecsim/profile.h"
#include "ecsim/bytes.h"
#include <string.h>

/* This is a process-image endpoint, not a motor/drive dynamics model. */
static bool
sm_range (struct ec_sim_slave *s, unsigned sm, size_t *start, size_t *size)
{
  const uint8_t *r = s->esc + 0x0800 + 8 * sm;
  *start = le16r (r);
  *size = le16r (r + 2);
  return (r[6] & 1) && !(r[7] & 1) && *start >= 0x1000
         && *size == s->sms[sm].size && *start + *size <= sizeof (s->esc)
         && (r[4] & 0x0f) == (sm == 2 ? 4 : 0)
         && ec_od_find (s, sm == 2 ? 0x1c12 : 0x1c13, 0)->data[0] == 1;
}

static void
image_to_od (struct ec_sim_slave *s, size_t start)
{
  for (size_t i = 0, off = 0; i < s->entry_count[0]; ++i)
    {
      const struct ec_pdo_entry *p = &s->entries[0][i];
      struct ec_od_entry *e = ec_od_find (s, p->index, p->sub);
      if (e)
        memcpy (e->data, s->esc + start + off, p->bits / 8);
      off += p->bits / 8;
    }
}

static void
od_to_image (struct ec_sim_slave *s, size_t start)
{
  for (size_t i = 0, off = 0; i < s->entry_count[1]; ++i)
    {
      const struct ec_pdo_entry *p = &s->entries[1][i];
      struct ec_od_entry *e = ec_od_find (s, p->index, p->sub);
      if (e)
        memcpy (s->esc + start + off, e->data, p->bits / 8);
      else
        memset (s->esc + start + off, 0, p->bits / 8);
      off += p->bits / 8;
    }
}

unsigned
ec_logical_access (struct ec_sim_slave *s, uint8_t cmd, uint32_t logical,
                   uint8_t *data, size_t len)
{
  if (len > ECSIM_MAX_FRAME
      || (s->state != EC_STATE_SAFEOP && s->state != EC_STATE_OP))
    return 0;
  uint8_t incoming[ECSIM_MAX_FRAME];
  memcpy (incoming, data, len); /* LRW must write the original output bytes. */
  size_t rx, rx_size, tx, tx_size;
  bool rx_enabled = sm_range (s, 2, &rx, &rx_size);
  bool tx_enabled = sm_range (s, 3, &tx, &tx_size);
  if (tx_enabled)
    od_to_image (s, tx);
  bool did_read = false, did_write = false;
  uint64_t db = (uint64_t)logical * 8, de = db + len * 8;
  for (unsigned f = 0; f < 4; ++f)
    {
      const uint8_t *r = s->esc + 0x0600 + 16 * f;
      unsigned bytes = le16r (r + 4);
      if (!(r[12] & 1) || !bytes || r[6] > 7 || r[7] > 7 || r[10] > 7)
        continue;
      uint64_t begin = (uint64_t)le32r (r) * 8 + r[6];
      uint64_t end = ((uint64_t)le32r (r) + bytes - 1) * 8 + r[7] + 1;
      uint64_t physical = (uint64_t)le16r (r + 8) * 8 + r[10];
      if (end <= begin || physical + end - begin > sizeof (s->esc) * 8u)
        continue;
      uint64_t lo = begin > db ? begin : db, hi = end < de ? end : de;
      if (lo >= hi)
        continue;
      bool read = cmd != EC_CMD_LWR && (r[11] & 1) && tx_enabled
                  && physical >= tx * 8
                  && physical + end - begin <= (tx + tx_size) * 8;
      bool write = cmd != EC_CMD_LRD && (r[11] & 2) && rx_enabled
                   && physical >= rx * 8
                   && physical + end - begin <= (rx + rx_size) * 8;
      for (uint64_t b = lo; b < hi && (read || write); ++b)
        {
          size_t d = (size_t)(b - db), p = (size_t)(physical + b - begin);
          uint8_t dm = (uint8_t)(1u << (d % 8)), pm = (uint8_t)(1u << (p % 8));
          if (read)
            data[d / 8] = (data[d / 8] & (uint8_t)~dm)
                          | ((s->esc[p / 8] & pm) ? dm : 0);
          /* SAFEOP acknowledges outputs but does not apply them. */
          if (write && s->state == EC_STATE_OP)
            s->esc[p / 8] = (s->esc[p / 8] & (uint8_t)~pm)
                            | ((incoming[d / 8] & dm) ? pm : 0);
        }
      did_read |= read;
      did_write |= write;
    }
  if (did_write)
    ec_watchdog_output (s, s->dc_now);
  if (did_write && s->state == EC_STATE_OP)
    image_to_od (s, rx);
  return (did_read ? 1 : 0) + (did_write ? (cmd == EC_CMD_LRW ? 2 : 1) : 0);
}
