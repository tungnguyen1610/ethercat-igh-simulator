#include "ecsim/simulation.h"

/* Minimal existing AL transitions; protocol validation can be extended here. */
void slave_apply_al_control(struct ec_sim_slave *s)
{
    uint8_t requested = s->esc[ESC_AL_CONTROL] & 0x0f;
    if (requested == EC_STATE_INIT || requested == EC_STATE_PREOP ||
        requested == EC_STATE_SAFEOP || requested == EC_STATE_OP) {
        s->state = requested;
        s->esc[ESC_AL_STATUS] = requested;
        s->esc[ESC_AL_STATUS + 1] = 0;
    }
}
