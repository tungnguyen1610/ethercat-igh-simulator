#include "ecsim/simulation.h"

static struct ec_sim_context ctx;

int
main (int argc, char **argv)
{
  if (argc != 4 || !ec_sim_load_topology (&ctx, argv[1], false)
      || ctx.slave_count != 3 || ctx.slaves[1].ports[1].connected_slave != 2)
    return 1;
  if (!ec_sim_load_topology (&ctx, argv[2], false) || ctx.slave_count != 15)
    return 1;
  /* Parent and outgoing parent port for each slave in wire order. */
  const int parents[] = { -1, 0, 1, 2, 0, 4, 5, 6, 7, 4, 9, 4, 11, 12, 13 };
  const int ports[] = { 0, 3, 1, 1, 2, 3, 1, 1, 1, 1, 1, 2, 3, 1, 1 };
  for (int i = 0; i < 15; ++i)
    if (!ctx.slaves[i].reachable
        || ctx.slaves[i].is_junction != (i == 0 || i == 4 || i == 11)
        || ctx.slaves[i].ports[0].connected_slave != parents[i]
        || (i && ctx.slaves[parents[i]].ports[ports[i]].connected_slave != i))
      return 1;
  ctx.slaves[0].esc[ESC_DL_CONTROL + 1] = 3u << 6;
  slave_refresh_bus (&ctx);
  for (int i = 0; i < 15; ++i)
    if (ctx.slaves[i].reachable != (i == 0 || i >= 4))
      return 1;
  ctx.slaves[0].esc[ESC_DL_CONTROL + 1] = 3u << 4;
  slave_refresh_bus (&ctx);
  for (int i = 0; i < 15; ++i)
    if (ctx.slaves[i].reachable != (i < 4))
      return 1;
  if (!ec_sim_load_topology (&ctx, argv[3], false))
    return 1;
  struct ec_sim_slave *compact = &ctx.slaves[0];
  if (compact->product != 0x1002 || sii_read_word (compact, 0x0a) != 0x1002
      || compact->map_index[0] != 0x1600 || compact->sms[2].size != 2
      || !ec_od_find (compact, 0x6071, 0) || ec_od_find (compact, 0x6060, 0))
    return 1;
  return 0;
}
