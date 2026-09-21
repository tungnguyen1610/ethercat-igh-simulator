#include "ecsim/simulation.h"
#include "ecsim/bytes.h"

void slave_update_dl_status(struct ec_sim_slave *s)
{
    uint16_t dl = 0;

    for (int p = 0; p < 4; ++p) {
        struct ec_sim_port *port = &s->ports[p];
        unsigned mode = (s->esc[ESC_DL_CONTROL + 1] >> (2 * p)) & 3;
        if (!port->link_up) port->auto_close_latched = true;
        if (!port->desc) port->loop_closed = true;
        else if (mode == 3) port->loop_closed = true;
        else if (mode == 2) port->loop_closed = false;
        else if (mode == 1)
            port->loop_closed = !port->link_up || port->auto_close_latched;
        else {
            port->loop_closed = !port->link_up;
            port->auto_close_latched = !port->link_up;
        }
    }

    for (int p = 0; p < 4; ++p) {
        if (s->ports[p].link_up)
            dl |= (uint16_t)(1u << (4 + p));
        if (s->ports[p].loop_closed)
            dl |= (uint16_t)(1u << (8 + 2 * p));
        if (s->ports[p].signal_detected)
            dl |= (uint16_t)(1u << (9 + 2 * p));
    }

    le16w(&s->esc[ESC_DL_STATUS], dl);
}

void slave_apply_dl_control(struct ec_sim_slave *s)
{
    for (int p = 0; p < 4; ++p)
        if (((s->esc[ESC_DL_CONTROL + 1] >> (2 * p)) & 3) == 1)
            s->ports[p].auto_close_latched = !s->ports[p].link_up;
    slave_update_dl_status(s);
}

void slave_set_linear_topology(struct ec_sim_context *ctx)
{
    /* P0 upstream, P1 downstream; P2/P3 absent. */
    for (size_t i = 0; i < ctx->slave_count; ++i) {
        struct ec_sim_slave *s = &ctx->slaves[i];
        for (int p = 0; p < 4; ++p) {
            s->ports[p] = (struct ec_sim_port) {
                .loop_closed = true, .connected_slave = -1
            };
        }
        s->ports[0] = (struct ec_sim_port) {
            .desc = 3, .link_up = true, .signal_detected = true,
            .connected_slave = i ? (int)i - 1 : -1
        };
        bool downstream = i + 1 < ctx->slave_count;
        s->ports[1] = (struct ec_sim_port) {
            .desc = 3, .link_up = downstream, .signal_detected = downstream,
            .loop_closed = !downstream,
            .connected_slave = downstream ? (int)i + 1 : -1
        };
        slave_update_dl_status(s);
    }
}

/* Frame traversal is limited to a single master and a linear cable chain.
 * Reachability is derived, never an independent injected status flag. */
void slave_refresh_bus(struct ec_sim_context *ctx)
{
    bool path = true;
    for (size_t i = 0; i < ctx->slave_count; ++i) {
        struct ec_sim_slave *s = &ctx->slaves[i];
        slave_update_dl_status(s);
        path = path && s->ports[0].link_up && !s->ports[0].loop_closed;
        s->reachable = path;
        path = path && s->ports[1].link_up && !s->ports[1].loop_closed &&
               s->ports[1].connected_slave == (int)i + 1;
    }
}

bool slave_set_downstream_link(struct ec_sim_context *ctx, size_t index, bool up)
{
    if (!ctx || index >= ctx->slave_count || index + 1 >= ctx->slave_count)
        return false;
    struct ec_sim_port *a = &ctx->slaves[index].ports[1];
    struct ec_sim_port *b = &ctx->slaves[index + 1].ports[0];
    a->link_up = b->link_up = up;
    a->signal_detected = b->signal_detected = up;
    slave_refresh_bus(ctx);
    return true;
}

