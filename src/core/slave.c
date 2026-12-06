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
    s->esc[0x0004] = 4;          /* FMMU count */
    s->esc[0x0005] = 4;          /* SM0/1 mailbox; SM2/3 profile metadata */
    s->esc[0x0006] = 4;
    s->esc[0x0007] = (uint8_t)((3u << 0) | (3u << 2)); /* P0/P1 MII */
    s->esc[0x0008] = 0x0c;       /* DC supported, 64-bit clock */
    s->esc[0x0141] = 0x05;       /* DC system-time loop and SYNC unit enabled. */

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

    s->vendor = ec_vendor;
    s->product = ec_product;
    s->revision = ec_revision;
    strcpy(s->device_name, "Example CST drive simulator");
    memcpy(s->sms, ec_sms, sizeof(s->sms));
    s->map_index[0] = ec_rx_index;
    s->map_index[1] = ec_tx_index;
    s->entry_count[0] = ec_rx_count;
    s->entry_count[1] = ec_tx_count;
    memcpy(s->entries[0], ec_rx_entries, ec_rx_count * sizeof(*ec_rx_entries));
    memcpy(s->entries[1], ec_tx_entries, ec_tx_count * sizeof(*ec_tx_entries));
    ec_od_init(s);
    sii_build(s);
}

void slave_set_junction_profile(struct ec_sim_slave *s)
{
    if (!s) return;
    s->is_junction = true;
    s->vendor = ec_junction_vendor;
    s->product = ec_junction_product;
    s->revision = ec_junction_revision;
    strcpy(s->device_name, "Example junction ESC simulator");
    s->od_count = 0;
    memset(&s->mailbox, 0, sizeof(s->mailbox));
    s->esc[0x0004] = 0;    /* No FMMUs used by the junction model. */
    s->esc[0x0005] = 0;    /* No Sync Managers. */
    s->esc[0x0006] = 0;
    s->esc[0x0007] = 0xff; /* P0/P1/P2/P3 are MII ports. */
    s->esc[0x0008] = 0;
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

bool ec_sim_init_cu1128(struct ec_sim_context *ctx, bool verbose)
{
    const size_t total_esc_count = 15; /* Three CU1128 ESCs and twelve motors. */
    if (total_esc_count > ECSIM_MAX_SLAVES ||
        !ec_sim_init(ctx, total_esc_count, verbose))
        return false;

    const size_t junction_positions[] = {0, 4, 11};
    for (size_t i = 0; i < 3; ++i)
        slave_set_junction_profile(&ctx->slaves[junction_positions[i]]);
    return slave_set_cu1128_topology(ctx);
}
