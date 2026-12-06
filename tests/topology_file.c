#include "ecsim/simulation.h"

static struct ec_sim_context ctx;

int main(int argc, char **argv)
{
    if (argc != 4 || !ec_sim_load_topology(&ctx, argv[1], false) ||
        ctx.slave_count != 3 || ctx.slaves[1].ports[1].connected_slave != 2)
        return 1;
    if (!ec_sim_load_topology(&ctx, argv[2], false) || ctx.slave_count != 6 ||
        !ctx.slaves[0].is_junction || ctx.slaves[0].ports[3].connected_slave != 1 ||
        ctx.slaves[0].ports[1].link_up ||
        ctx.slaves[0].ports[2].connected_slave != 4)
        return 1;
    for (int i = 1; i <= 3; ++i) {
        struct ec_sim_slave *motor = &ctx.slaves[i];
        if (motor->is_junction || !motor->ports[0].link_up ||
            motor->ports[0].connected_slave != i - 1 ||
            motor->ports[1].link_up != (i < 3) ||
            motor->ports[1].connected_slave != (i < 3 ? i + 1 : -1)) return 1;
    }
    for (int i = 4; i < 6; ++i)
        if (!ctx.slaves[i].is_junction || !ctx.slaves[i].reachable ||
            (i < 5 && ctx.slaves[i].ports[2].connected_slave != i + 1)) return 1;
    ctx.slaves[0].esc[ESC_DL_CONTROL + 1] = 3u << 6;
    slave_refresh_bus(&ctx);
    if (ctx.slaves[1].reachable || ctx.slaves[2].reachable ||
        ctx.slaves[3].reachable || !ctx.slaves[5].reachable) return 1;
    ctx.slaves[0].esc[ESC_DL_CONTROL + 1] = 3u << 4;
    slave_refresh_bus(&ctx);
    if (!ctx.slaves[1].reachable || !ctx.slaves[3].reachable ||
        ctx.slaves[4].reachable || ctx.slaves[5].reachable) return 1;
    if (!ec_sim_load_topology(&ctx, argv[3], false)) return 1;
    struct ec_sim_slave *compact = &ctx.slaves[0];
    if (compact->product != 0x1002 || sii_read_word(compact, 0x0a) != 0x1002 ||
        compact->map_index[0] != 0x1600 || compact->sms[2].size != 2 ||
        !ec_od_find(compact, 0x6071, 0) || ec_od_find(compact, 0x6060, 0)) return 1;
    return 0;
}
