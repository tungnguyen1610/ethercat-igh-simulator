#include "ecsim/simulation.h"
#include "ecsim/bytes.h"
#include <stdio.h>

/* Opt-in timing experiment, not a complete ESC watchdog-register model.
 * Arm on the first accepted output write, including SAFEOP. */
static bool
enabled (const struct ec_sim_slave *s)
{
  return s->watchdog_ns && (s->esc[0x0814] & 0x40) && (s->esc[0x0816] & 1)
         && !(s->esc[0x0817] & 1)
         && (s->state == EC_STATE_SAFEOP || s->state == EC_STATE_OP);
}
void
ec_watchdog_tick (struct ec_sim_slave *s, uint64_t now)
{
  if (!enabled (s))
    {
      s->watchdog_armed = false;
      return;
    }
  if (!s->watchdog_armed || (s->esc[ESC_AL_STATUS] & 0x10))
    return;
  if (now - s->watchdog_last_output_ns < s->watchdog_ns)
    return;
  s->state = EC_STATE_SAFEOP;
  le16w (s->esc + ESC_AL_STATUS, EC_STATE_SAFEOP | 0x10);
  le16w (s->esc + ESC_AL_STATUS_CODE, 0x001b);
  s->watchdog_armed = false;
  fprintf (stderr,
           "SM watchdog slave=%u gap_ns=%llu limit_ns=%llu -> SAFEOP+ERROR "
           "0x001b\n",
           s->ring_position,
           (unsigned long long)(now - s->watchdog_last_output_ns),
           (unsigned long long)s->watchdog_ns);
}
void
ec_watchdog_output (struct ec_sim_slave *s, uint64_t now)
{
  if (!enabled (s) || (s->esc[ESC_AL_STATUS] & 0x10))
    return;
  s->watchdog_last_output_ns = now;
  s->watchdog_armed = true;
}
