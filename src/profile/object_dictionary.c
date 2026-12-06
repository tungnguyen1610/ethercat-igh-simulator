#include "ecsim/simulation.h"
#include "ecsim/profile.h"
#include "ecsim/bytes.h"
#include <assert.h>
#include <string.h>

static void
add (struct ec_sim_slave *s, uint16_t index, uint8_t sub, uint8_t size,
     uint16_t type, bool writable, uint32_t value, const char *name)
{
  assert (s->od_count < ECSIM_OD_MAX && size <= ECSIM_OD_BYTES);
  struct ec_od_entry *e = &s->od[s->od_count++];
  *e = (struct ec_od_entry){ .index = index,
                             .sub = sub,
                             .size = size,
                             .type = type,
                             .writable = writable,
                             .name = name };
  le32w (e->data, value);
}

struct ec_od_entry *
ec_od_find (struct ec_sim_slave *s, uint16_t index, uint8_t sub)
{
  for (size_t i = 0; i < s->od_count; ++i)
    if (s->od[i].index == index && s->od[i].sub == sub)
      return &s->od[i];
  return NULL;
}

void
ec_od_init (struct ec_sim_slave *s)
{
  s->od_count = 0;
  add (s, 0x1000, 0, 4, 7, false, 0x00020192, "Device type");
  add (s, 0x1001, 0, 1, 5, false, 0, "Error register");
  const char *name = s->device_name;
  add (s, 0x1008, 0, (uint8_t)strlen (name), 9, false, 0, "Device name");
  memcpy (s->od[s->od_count - 1].data, name, strlen (name));
  add (s, 0x1018, 0, 1, 5, false, 4, "Identity");
  add (s, 0x1018, 1, 4, 7, false, s->vendor, "Vendor ID");
  add (s, 0x1018, 2, 4, 7, false, s->product, "Product code");
  add (s, 0x1018, 3, 4, 7, false, s->revision, "Revision");
  add (s, 0x1018, 4, 4, 7, false, 0x53494d01u + s->ring_position,
       "Serial number");
  /* ESI DT10F1: startup error settings, stored without fault simulation. */
  add (s, 0x10f1, 0, 1, 5, false, 2, "Error Settings");
  add (s, 0x10f1, 1, 4, 7, true, 1, "Local Error Reaction");
  add (s, 0x10f1, 2, 2, 6, true, 4, "Sync Error Counter Limit");
  add (s, 0x1c00, 0, 1, 5, false, 4, "Sync manager types");
  for (unsigned i = 1; i <= 4; ++i)
    add (s, 0x1c00, i, 1, 5, false, i, "SM type");
  for (unsigned dir = 0; dir < 2; ++dir)
    {
      const struct ec_pdo_entry *entries = dir ? s->entries[1] : s->entries[0];
      size_t count = dir ? s->entry_count[1] : s->entry_count[0];
      uint16_t map = dir ? s->map_index[1] : s->map_index[0];
      uint16_t assign = dir ? 0x1c13 : 0x1c12;
      add (s, assign, 0, 1, 5, true, 1, "PDO assignment");
      add (s, assign, 1, 2, 6, true, map, "Assigned PDO");
      add (s, map, 0, 1, 5, false, count, "Fixed PDO mapping");
      for (size_t i = 0; i < count; ++i)
        {
          const struct ec_pdo_entry *e = &entries[i];
          add (s, map, i + 1, 4, 7, false,
               ((uint32_t)e->index << 16) | ((uint32_t)e->sub << 8) | e->bits,
               e->name);
          if (e->index && !ec_od_find (s, e->index, e->sub))
            add (s, e->index, e->sub, e->bits / 8, e->type, !dir, 0, e->name);
        }
    }
  const uint16_t indices[] = { 0x6060, 0x6061, 0x6041, 0x6072 };
  const uint16_t defaults[] = { 10, 10, 0x0040, 1000 };
  for (size_t i = 0; i < 4; ++i)
    {
      struct ec_od_entry *e = ec_od_find (s, indices[i], 0);
      if (e)
        le16w (e->data, defaults[i]);
    }
  add (s, 0x6502, 0, 4, 7, false, 1u << 9, "Supported drive modes");
}

uint32_t
ec_od_write (struct ec_sim_slave *s, struct ec_od_entry *e,
             const uint8_t *data, size_t len)
{
  if (!e->writable)
    return 0x06010002;
  if (len != e->size)
    return 0x06070010;
  if (e->index == 0x6060 && data[0] != 10)
    return 0x06090030;
  if (e->index == 0x1c12 || e->index == 0x1c13)
    {
      if (s->state != EC_STATE_PREOP)
        return 0x08000022;
      if (!e->sub && data[0] > 1)
        return 0x06090030;
      if (e->sub)
        {
          if (ec_od_find (s, e->index, 0)->data[0])
            return 0x08000022;
          if (le16r (data)
              != (e->index == 0x1c12 ? s->map_index[0] : s->map_index[1]))
            return 0x06090030;
        }
    }
  memcpy (e->data, data, len);
  return 0;
}
