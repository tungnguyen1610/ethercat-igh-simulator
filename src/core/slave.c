#include "ecsim/simulation.h"
#include "ecsim/bytes.h"
#include <string.h>

void slave_init(struct ec_sim_slave *s, uint16_t ring_position, bool verbose)
{
    memset(s, 0, sizeof(*s));
    s->ring_position = ring_position;
    s->station_address = 0;
    s->alias_address = 0;
    s->state = EC_STATE_INIT;
    s->reachable = true;
    s->drop_al_status = false;
    s->verbose = verbose;

    /* ESC identification/base registers. */
    s->esc[0x0000] = 0x01;       /* type */
    s->esc[0x0001] = 0x00;       /* revision */
    le16w(&s->esc[0x0002], 0x0001); /* build */
    s->esc[0x0004] = 0;          /* FMMU count */
    s->esc[0x0005] = 0;          /* Sync Manager count: none in M2 */
    s->esc[0x0006] = 0;
    s->esc[0x0007] = (uint8_t)((3u << 0) | (3u << 2)); /* P0/P1 MII */
    s->esc[0x0008] = 0;          /* no DC */

    le16w(&s->esc[ESC_STATION_ADDRESS], 0);
    le16w(&s->esc[ESC_ALIAS_ADDRESS], 0);
    le16w(&s->esc[ESC_AL_STATUS], EC_STATE_INIT);
    le16w(&s->esc[ESC_AL_STATUS_CODE], 0);

    for (int p = 0; p < 4; ++p) {
        s->ports[p].desc = 0;
        s->ports[p].link_up = false;
        s->ports[p].loop_closed = true;
        s->ports[p].signal_detected = false;
        s->ports[p].connected_slave = -1;
    }

    sii_build(s);
}


void slave_tick(struct ec_sim_slave *s)
{
    /* Faults are explicit: normal operation has no periodic response loss. */
    slave_update_dl_status(s);
}


bool ec_sim_init(struct ec_sim_context *ctx, size_t count, bool verbose)
{
    if (!ctx || !count || count > ECSIM_MAX_SLAVES) return false;
    memset(ctx, 0, sizeof(*ctx));
    ctx->slave_count = count;
    ctx->verbose = verbose;
    ctx->topology.type = EC_SIM_TOPO_LINEAR;
    ctx->topology.slave_count = count;
    for (size_t i = 0; i < count; ++i) slave_init(&ctx->slaves[i], i, verbose);
    slave_set_linear_topology(ctx);
    slave_refresh_bus(ctx);
    return true;
}
