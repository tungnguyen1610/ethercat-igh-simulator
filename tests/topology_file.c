#include "ecsim/simulation.h"

static struct ec_sim_context ctx;

int main(int argc, char **argv)
{
    if (argc != 3 || !ec_sim_load_topology(&ctx, argv[1], false) ||
        ctx.slave_count != 3 || ctx.slaves[1].ports[1].connected_slave != 2)
        return 1;
    if (!ec_sim_load_topology(&ctx, argv[2], false) || ctx.slave_count != 5 ||
        !ctx.slaves[0].is_junction || ctx.slaves[0].ports[3].connected_slave != 1 ||
        ctx.slaves[0].ports[1].connected_slave != 3 ||
        ctx.slaves[0].ports[2].connected_slave != 4)
        return 1;
    ctx.slaves[0].esc[ESC_DL_CONTROL + 1] = 3u << 6;
    slave_refresh_bus(&ctx);
    return ctx.slaves[1].reachable || ctx.slaves[2].reachable ||
           !ctx.slaves[3].reachable || !ctx.slaves[4].reachable;
}
