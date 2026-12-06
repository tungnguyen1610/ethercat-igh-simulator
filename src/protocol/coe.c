#include "ecsim/simulation.h"
#include "ecsim/bytes.h"
#include <string.h>

static size_t
abort_sdo (uint8_t *out, uint16_t index, uint8_t sub, uint32_t code)
{
  le16w (out, 0x2000);
  out[2] = 0x80;
  le16w (out + 3, index);
  out[5] = sub;
  le32w (out + 6, code);
  return 10;
}

static uint32_t
missing (struct ec_sim_slave *s, uint16_t index)
{
  for (size_t i = 0; i < s->od_count; ++i)
    if (s->od[i].index == index)
      return 0x06090011;
  return 0x06020000;
}

static size_t
info_error (uint8_t *out, uint32_t code)
{
  le16w (out, 0x8000);
  out[2] = 7;
  le32w (out + 6, code);
  return 10;
}

static size_t
info (struct ec_sim_slave *s, const uint8_t *in, size_t len, uint8_t *out,
      size_t cap)
{
  if (len < 8)
    return info_error (out, 0x05040001);
  uint16_t index = le16r (in + 6);
  le16w (out, 0x8000);
  if (in[2] == 1)
    {
      uint16_t indices[ECSIM_OD_MAX];
      size_t n = 0;
      for (size_t i = 0; i < s->od_count; ++i)
        {
          uint16_t idx = s->od[i].index;
          size_t j = 0;
          while (j < n && indices[j] < idx)
            ++j;
          if (j < n && indices[j] == idx)
            continue;
          memmove (indices + j + 1, indices + j, (n - j) * sizeof (*indices));
          indices[j] = idx;
          ++n;
        }
      out[2] = 2;
      le16w (out + 6, index);
      if (index == 0)
        {
          le16w (out + 8, n);
          return 18;
        }
      if (index != 1)
        return info_error (out, 0x06010000);
      if (8 + 2 * n > cap)
        return info_error (out, 0x05040005);
      for (size_t i = 0; i < n; ++i)
        le16w (out + 8 + 2 * i, indices[i]);
      return 8 + 2 * n;
    }
  struct ec_od_entry *e = ec_od_find (s, index, 0);
  if (!e)
    return info_error (out, missing (s, index));
  if (in[2] == 3)
    {
      out[2] = 4;
      le16w (out + 6, index);
      le16w (out + 8, e->type);
      uint8_t max = 0;
      for (size_t i = 0; i < s->od_count; ++i)
        if (s->od[i].index == index && s->od[i].sub > max)
          max = s->od[i].sub;
      out[10] = max;
      out[11] = max ? 9 : 7; /* RECORD / VAR */
      size_t n = strlen (e->name);
      if (n > cap - 12)
        n = cap - 12;
      memcpy (out + 12, e->name, n);
      return 12 + n;
    }
  if (in[2] == 5 && len >= 10)
    {
      e = ec_od_find (s, index, in[8]);
      if (!e)
        return info_error (out, missing (s, index));
      out[2] = 6;
      le16w (out + 6, index);
      out[8] = e->sub;
      out[9] = 1;
      le16w (out + 10, e->type);
      le16w (out + 12, e->size * 8);
      le16w (out + 14, e->writable ? 0x3f : 7);
      size_t n = strlen (e->name);
      if (n > cap - 16)
        n = cap - 16;
      memcpy (out + 16, e->name, n);
      return 16 + n;
    }
  return info_error (out, 0x05040001);
}

/* Expedited scalar SDOs and normal uploads fitting a single mailbox.
 * Unsupported Complete Access and segmented transfers abort explicitly. */
size_t
ec_coe_request (struct ec_sim_slave *s, const uint8_t *in, size_t len,
                uint8_t *out, size_t cap)
{
  if (cap < 18)
    return 0;
  memset (out, 0, cap);
  if (len < 2)
    return 0;
  unsigned service = le16r (in) >> 12;
  if (service == 8)
    return info (s, in, len, out, cap);
  if (service != 2 || len < 6)
    return 0;
  uint16_t index = le16r (in + 3);
  uint8_t sub = in[5], cmd = in[2];
  if (cmd == 0x80)
    return 0; /* client abort has no response */
  if (len < 10)
    return abort_sdo (out, index, sub, 0x05040001);
  if (cmd & 0x10)
    return abort_sdo (out, index, sub, 0x06010000);
  struct ec_od_entry *e = ec_od_find (s, index, sub);
  if (!e)
    return abort_sdo (out, index, sub, missing (s, index));
  le16w (out, 0x3000);
  le16w (out + 3, index);
  out[5] = sub;
  if (cmd == 0x40)
    {
      if (e->size <= 4)
        {
          out[2] = 0x43 | ((4 - e->size) << 2);
          memcpy (out + 6, e->data, e->size);
          return 10;
        }
      if ((size_t)e->size + 10 > cap)
        return abort_sdo (out, index, sub, 0x05040005);
      out[2] = 0x41;
      le32w (out + 6, e->size);
      memcpy (out + 10, e->data, e->size);
      return 10 + e->size;
    }
  if ((cmd & 0xe0) == 0x20)
    {
      size_t n;
      const uint8_t *value;
      if (cmd & 2)
        {
          n = (cmd & 1) ? 4 - ((cmd >> 2) & 3) : 4;
          value = in + 6;
        }
      else
        {
          if (!(cmd & 1))
            return abort_sdo (out, index, sub, 0x05040001);
          n = le32r (in + 6);
          value = in + 10;
          if (n != len - 10)
            return abort_sdo (out, index, sub, 0x06070010);
        }
      uint32_t error = ec_od_write (s, e, value, n);
      if (error)
        return abort_sdo (out, index, sub, error);
      out[2] = 0x60;
      return 10;
    }
  return abort_sdo (out, index, sub, 0x05040001);
}
