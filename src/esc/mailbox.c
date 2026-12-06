#include "ecsim/simulation.h"
#include "ecsim/bytes.h"
#include <string.h>

static bool
config (struct ec_sim_slave *s, unsigned sm, uint16_t *start, uint16_t *size)
{
  const uint8_t *r = s->esc + 0x0800 + 8 * sm;
  *start = le16r (r);
  *size = le16r (r + 2);
  return s->state != EC_STATE_INIT && (r[6] & 1) && !(r[7] & 1)
         && *start >= 0x1000 && *size >= 34 && *size <= ECSIM_MBOX_SIZE
         && (size_t)*start + *size <= sizeof (s->esc)
         && (r[4] & 0x0f) == (sm ? 2 : 6);
}

void
ec_mailbox_refresh (struct ec_sim_slave *s)
{
  if (s->state == EC_STATE_INIT)
    s->mailbox.full = false;
  s->esc[0x0805] &= (uint8_t)~8u; /* requests consumed synchronously */
  s->esc[0x080d] = (s->esc[0x080d] & ~8u) | (s->mailbox.full ? 8 : 0);
}

int
ec_mailbox_read (struct ec_sim_slave *s, uint16_t address, uint8_t *out,
                 size_t len)
{
  uint16_t start, size;
  bool enabled = config (s, 1, &start, &size);
  ec_mailbox_refresh (s);
  if (!size || address < start || (size_t)address >= (size_t)start + size)
    return -1;
  if (!enabled || !s->mailbox.full
      || (size_t)address + len > (size_t)start + size)
    return 0;
  memcpy (out, s->mailbox.response + address - start, len);
  if (len && (size_t)address + len == (size_t)start + size)
    s->mailbox.full = false;
  ec_mailbox_refresh (s);
  return 1;
}

int
ec_mailbox_write (struct ec_sim_slave *s, uint16_t address,
                  const uint8_t *data, size_t len)
{
  uint16_t start, size, tx_start, tx_size;
  bool enabled = config (s, 0, &start, &size);
  if (!size || address < start || (size_t)address >= (size_t)start + size)
    return -1;
  if (!enabled || !config (s, 1, &tx_start, &tx_size) || s->mailbox.full
      || (size_t)address + len > (size_t)start + size)
    return 0;
  memcpy (s->esc + address, data, len);
  if (!len || (size_t)address + len != (size_t)start + size)
    return 1;
  const uint8_t *in = s->esc + start;
  uint8_t *out = s->mailbox.response;
  memset (out, 0, ECSIM_MBOX_SIZE);
  memcpy (out + 2, in + 2, 3);
  out[5] = in[5] & 0x70;
  size_t payload = le16r (in), response = 0;
  uint16_t error = 0;
  if (payload > size - 6u || payload < 2)
    error = 8;
  else if ((in[5] & 15) != 3)
    error = 2;
  else if (in[4] & 0x3f)
    error = 3;
  else
    {
      out[5] |= 3;
      response = ec_coe_request (s, in + 6, payload, out + 6, tx_size - 6);
      if (!response && payload >= 3 && (le16r (in + 6) >> 12) == 2
          && in[8] == 0x80)
        return 1;
      if (!response)
        error = 4;
    }
  if (error)
    {
      out[5] &= 0x70;
      le16w (out + 6, 1);
      le16w (out + 8, error);
      response = 4;
    }
  le16w (out, (uint16_t)response);
  s->mailbox.full = true;
  ec_mailbox_refresh (s);
  return 1;
}
