#include "ecsim/simulation.h"
#include "ecsim/bytes.h"

void
slave_update_dl_status (struct ec_sim_slave *s)
{
  uint16_t dl = 0;

  for (int p = 0; p < 4; ++p)
    {
      struct ec_sim_port *port = &s->ports[p];
      unsigned mode = (s->esc[ESC_DL_CONTROL + 1] >> (2 * p)) & 3;
      if (!port->link_up)
        port->auto_close_latched = true;
      if (!port->desc)
        port->loop_closed = true;
      else if (mode == 3)
        port->loop_closed = true;
      else if (mode == 2)
        port->loop_closed = false;
      else if (mode == 1)
        port->loop_closed = !port->link_up || port->auto_close_latched;
      else
        {
          port->loop_closed = !port->link_up;
          port->auto_close_latched = !port->link_up;
        }
    }

  for (int p = 0; p < 4; ++p)
    {
      if (s->ports[p].link_up)
        dl |= (uint16_t)(1u << (4 + p));
      if (s->ports[p].loop_closed)
        dl |= (uint16_t)(1u << (8 + 2 * p));
      if (s->ports[p].signal_detected)
        dl |= (uint16_t)(1u << (9 + 2 * p));
    }

  le16w (&s->esc[ESC_DL_STATUS], dl);
}

void
slave_apply_dl_control (struct ec_sim_slave *s)
{
  for (int p = 0; p < 4; ++p)
    if (((s->esc[ESC_DL_CONTROL + 1] >> (2 * p)) & 3) == 1)
      s->ports[p].auto_close_latched = !s->ports[p].link_up;
  slave_update_dl_status (s);
}

void
slave_set_linear_topology (struct ec_sim_context *ctx)
{
  /* P0 upstream, P1 downstream; P2/P3 absent. */
  for (size_t i = 0; i < ctx->slave_count; ++i)
    {
      struct ec_sim_slave *s = &ctx->slaves[i];
      for (int p = 0; p < 4; ++p)
        {
          s->ports[p] = (struct ec_sim_port){ .loop_closed = true,
                                              .connected_slave = -1 };
        }
      s->ports[0]
          = (struct ec_sim_port){ .desc = 3,
                                  .link_up = true,
                                  .signal_detected = true,
                                  .connected_slave = i ? (int)i - 1 : -1 };
      bool downstream = i + 1 < ctx->slave_count;
      s->ports[1] = (struct ec_sim_port){ .desc = 3,
                                          .link_up = downstream,
                                          .signal_detected = downstream,
                                          .loop_closed = !downstream,
                                          .connected_slave
                                          = downstream ? (int)i + 1 : -1 };
      slave_update_dl_status (s);
    }
}

static void
connect_ports (struct ec_sim_context *ctx, size_t a, int port_a, size_t b,
               int port_b)
{
  ctx->slaves[a].ports[port_a]
      = (struct ec_sim_port){ .desc = 3,
                              .link_up = true,
                              .signal_detected = true,
                              .connected_slave = (int)b };
  ctx->slaves[b].ports[port_b]
      = (struct ec_sim_port){ .desc = 3,
                              .link_up = true,
                              .signal_detected = true,
                              .connected_slave = (int)a };
}

static void
connect_motor_branch (struct ec_sim_context *ctx, size_t junction,
                      int junction_port, size_t start, size_t count)
{
  if (!count)
    return;
  connect_ports (ctx, junction, junction_port, start, 0);
  for (size_t i = start; i + 1 < start + count; ++i)
    connect_ports (ctx, i, 1, i + 1, 0);
  ctx->slaves[start + count - 1].ports[1] = (struct ec_sim_port){
    .desc = 3, .loop_closed = true, .connected_slave = -1
  };
}

bool
slave_set_cu1128_topology (struct ec_sim_context *ctx)
{
  if (!ctx || ctx->slave_count != 15)
    return false;

  const size_t j0 = 0, j1 = 4, j2 = 11;
  if (!ctx->slaves[j0].is_junction || !ctx->slaves[j1].is_junction
      || !ctx->slaves[j2].is_junction)
    return false;

  for (size_t i = 0; i < ctx->slave_count; ++i)
    {
      for (int p = 0; p < 4; ++p)
        {
          ctx->slaves[i].ports[p]
              = (struct ec_sim_port){ .desc
                                      = ctx->slaves[i].is_junction ? 3 : 0,
                                      .loop_closed = true,
                                      .connected_slave = -1 };
        }
    }

  /* CU1128 internal traversal is P0 -> P3 -> P1 -> P2. P3 and P1
   * are external branches; P2 links to the next internal ESC. */
  ctx->slaves[j0].ports[0] = (struct ec_sim_port){
    .desc = 3, .link_up = true, .signal_detected = true, .connected_slave = -1
  };
  connect_motor_branch (ctx, j0, 3, 1, 3);
  connect_ports (ctx, j0, 2, j1, 0);

  connect_motor_branch (ctx, j1, 3, 5, 4);
  connect_motor_branch (ctx, j1, 1, 9, 2);
  connect_ports (ctx, j1, 2, j2, 0);
  connect_motor_branch (ctx, j2, 3, 12, 3);

  ctx->topology.type = EC_SIM_TOPO_CU1128;
  ctx->topology.slave_count = ctx->slave_count;
  for (size_t i = 0; i < ctx->slave_count; ++i)
    slave_update_dl_status (&ctx->slaves[i]);
  slave_refresh_bus (ctx);
  return true;
}

static bool
port_open (const struct ec_sim_slave *s, int port)
{
  return s->ports[port].desc && s->ports[port].link_up
         && !s->ports[port].loop_closed;
}

void
slave_refresh_bus (struct ec_sim_context *ctx)
{
  if (!ctx)
    return;
  for (size_t i = 0; i < ctx->slave_count; ++i)
    {
      slave_update_dl_status (&ctx->slaves[i]);
      ctx->slaves[i].reachable = false;
    }

  /* Nodes are numbered in wire order, so a parent precedes its children. */
  if (ctx->slave_count)
    ctx->slaves[0].reachable = port_open (&ctx->slaves[0], 0);
  for (size_t i = 0; i < ctx->slave_count; ++i)
    {
      struct ec_sim_slave *s = &ctx->slaves[i];
      if (!s->reachable)
        continue;
      for (int p = 1; p < 4; ++p)
        {
          int child = s->ports[p].connected_slave;
          if (child > (int)i && (size_t)child < ctx->slave_count
              && port_open (s, p))
            ctx->slaves[child].reachable = port_open (&ctx->slaves[child], 0);
        }
    }

  /* Deterministic 100 ns one-way links; capture only the reachable route.
   * The last slave has no downstream round trip. No real sleeps are added. */
  size_t reachable = 0;
  for (size_t i = 0; i < ctx->slave_count; ++i)
    if (ctx->slaves[i].reachable)
      ++reachable;
  size_t rank = 0;
  for (size_t i = 0; i < ctx->slave_count; ++i)
    {
      struct ec_sim_slave *s = &ctx->slaves[i];
      if (s->reachable)
        {
          s->dc_rx_delay = (uint32_t)rank * 100u;
          s->dc_return_delay = (uint32_t)(reachable - rank - 1) * 200u;
          ++rank;
        }
      else
        {
          s->dc_rx_delay = s->dc_return_delay = 0;
        }
    }
}

bool
slave_set_downstream_link (struct ec_sim_context *ctx, size_t index, bool up)
{
  if (!ctx || ctx->topology.type != EC_SIM_TOPO_LINEAR
      || index >= ctx->slave_count || index + 1 >= ctx->slave_count)
    return false;
  struct ec_sim_port *a = &ctx->slaves[index].ports[1];
  struct ec_sim_port *b = &ctx->slaves[index + 1].ports[0];
  a->link_up = b->link_up = up;
  a->signal_detected = b->signal_detected = up;
  slave_refresh_bus (ctx);
  return true;
}
