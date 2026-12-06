#include "ecsim/simulation.h"
#include "ecsim/profile.h"
#include "ecsim/bytes.h"
#include <stdio.h>
#define CHECK(x)                                                              \
  do                                                                          \
    {                                                                         \
      if (!(x))                                                               \
        {                                                                     \
          fprintf (stderr, "FAIL line %d: %s\n", __LINE__, #x);               \
          return 1;                                                           \
        }                                                                     \
    }                                                                         \
  while (0)
static struct ec_sim_slave s;
static void
control (uint8_t value)
{
  s.esc[ESC_AL_CONTROL] = value;
  slave_apply_al_control (&s);
}
int
main (void)
{
  slave_init (&s, 0, false);
  s.watchdog_ns = 10000000; /* Synthetic 10 ms threshold. */
  control (EC_STATE_SAFEOP);
  le16w (s.esc + 0x0810, ec_sms[2].start);
  le16w (s.esc + 0x0812, ec_sms[2].size);
  s.esc[0x0814] = 0x44;
  s.esc[0x0816] = 1;
  ec_od_find (&s, 0x1c12, 0)->data[0] = 1;
  le16w (s.esc + 0x0604, 16);
  s.esc[0x0607] = 7;
  le16w (s.esc + 0x0608, ec_sms[2].start);
  s.esc[0x060b] = 2;
  s.esc[0x060c] = 1;
  uint8_t data[16] = { 0 };
  ec_watchdog_tick (&s, 1000000000);
  CHECK (!(s.esc[ESC_AL_STATUS] & 0x10)); /* Not armed before first output. */
  s.dc_now = 1000000000;
  CHECK (ec_logical_access (&s, EC_CMD_LWR, 0, data, 16) == 1
         && s.watchdog_armed);
  ec_watchdog_tick (&s, 1009000000);
  CHECK (!(s.esc[ESC_AL_STATUS] & 0x10));
  s.dc_now = 1009000000;
  CHECK (ec_logical_access (&s, EC_CMD_LWR, 0, data, 16) == 1);
  ec_watchdog_tick (&s, 1018000000);
  CHECK (!(s.esc[ESC_AL_STATUS] & 0x10));
  /* Input/unmapped accesses must not refresh the output timer. */
  s.dc_now = 1018500000;
  CHECK (ec_logical_access (&s, EC_CMD_LRD, 0, data, 16) == 0);
  CHECK (ec_logical_access (&s, EC_CMD_LWR, 4096, data, 16) == 0);
  ec_watchdog_tick (&s, 1019000000);
  CHECK (s.esc[ESC_AL_STATUS] == 0x14
         && le16r (s.esc + ESC_AL_STATUS_CODE) == 0x1b);
  control (EC_STATE_INIT);
  CHECK (s.esc[ESC_AL_STATUS]
         == 0x14); /* Fault persists across master reruns. */
  control (EC_STATE_OP);
  CHECK (s.esc[ESC_AL_STATUS] == 0x14);
  control (0x14);
  CHECK (s.esc[ESC_AL_STATUS] == 4 && le16r (s.esc + ESC_AL_STATUS_CODE) == 0);
  control (EC_STATE_INIT);
  CHECK (s.state == EC_STATE_INIT);
  control (EC_STATE_OP);
  s.dc_now = 2000000000;
  CHECK (ec_logical_access (&s, EC_CMD_LWR, 0, data, 16) == 1);
  ec_watchdog_tick (&s, 2031000000); /* Captured 31 ms gap. */
  CHECK (s.esc[ESC_AL_STATUS] == 0x14);
  control (0x14);
  control (EC_STATE_OP);
  s.watchdog_ns = 100000000;
  s.dc_now = 3000000000;
  CHECK (ec_logical_access (&s, EC_CMD_LWR, 0, data, 16) == 1);
  ec_watchdog_tick (&s, 3031000000);
  CHECK (s.esc[ESC_AL_STATUS] == 8); /* Same gap does not trip 100 ms. */
  s.esc[0x0814] &= (uint8_t)~0x40;
  ec_watchdog_tick (&s, 4000000000);
  CHECK (s.esc[ESC_AL_STATUS] == 8 && !s.watchdog_armed);
  puts ("Watchdog timing and AL recovery tests passed");
  return 0;
}
