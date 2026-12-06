#include "ecsim/simulation.h"
#include "ecsim/bytes.h"

/* Minimal existing AL transitions; protocol validation can be extended here.
 */
void
slave_apply_al_control (struct ec_sim_slave *s)
{
  uint8_t requested = s->esc[ESC_AL_CONTROL] & 0x0f;
  if (s->esc[ESC_AL_STATUS] & 0x10)
    {
      if (!(s->esc[ESC_AL_CONTROL] & 0x10))
        return;
      /* This experiment clears latched faults only via explicit ACK. */
      if (requested != s->state && requested != EC_STATE_INIT)
        return;
      s->esc[ESC_AL_STATUS] = s->state;
      le16w (s->esc + ESC_AL_STATUS_CODE, 0);
      s->watchdog_armed = false;
    }
  if (requested == EC_STATE_INIT || requested == EC_STATE_PREOP
      || requested == EC_STATE_SAFEOP || requested == EC_STATE_OP)
    {
      s->state = requested;
      s->esc[ESC_AL_STATUS] = requested;
      s->esc[ESC_AL_STATUS + 1] = 0;
      ec_mailbox_refresh (s);
    }
}
