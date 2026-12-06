/* Register and linear-bus regression tests.
 * Each case starts with a fresh three-slave chain; no TAP/root/IgH required. */
#include "ecsim.h"
#include <stdio.h>
#include <string.h>

static struct ec_sim_context ctx;
static unsigned checks, failures;
static void put16(uint8_t *p, uint16_t v) { p[0] = v; p[1] = v >> 8; }
static uint16_t get16(const uint8_t *p) { return p[0] | (uint16_t)p[1] << 8; }

static void reset(void)
{
    ec_sim_init(&ctx, 3, false);
    for (unsigned i = 0; i < 3; ++i) {
        ctx.slaves[i].station_address = 0x1000 + i;
        put16(ctx.slaves[i].esc + ESC_STATION_ADDRESS, 0x1000 + i);
    }
    slave_set_linear_topology(&ctx);
}

static void reset_cu1128(void)
{
    ec_sim_init_cu1128(&ctx, false);
    for (unsigned i = 0; i < ctx.slave_count; ++i) {
        ctx.slaves[i].station_address = 0x1000 + i;
        put16(ctx.slaves[i].esc + ESC_STATION_ADDRESS, 0x1000 + i);
    }
}

static unsigned exchange(uint8_t cmd, uint16_t adp, uint16_t ado,
                         uint8_t *bytes, unsigned len, uint16_t *returned_adp)
{
    uint8_t frame[ECSIM_MAX_FRAME] = {0};
    frame[12] = 0x88; frame[13] = 0xa4;
    put16(frame + 14, 0x1000 | (12 + len));
    frame[16] = cmd;
    put16(frame + 18, adp);
    put16(frame + 20, ado);
    put16(frame + 22, len);
    memcpy(frame + 26, bytes, len);
    int rc = ec_process_frame(&ctx, frame, 28 + len);
    if (rc != 1) return 0xffff;
    memcpy(bytes, frame + 26, len);
    if (returned_adp) *returned_adp = get16(frame + 18);
    return get16(frame + 26 + len);
}

static void check(const char *name, int ok)
{
    ++checks;
    if (!ok) ++failures;
    printf("%s %s\n", ok ? "PASS" : "FAIL", name);
}

int main(void)
{
    uint8_t d[2]; unsigned wc; uint16_t adp;
    reset();
    d[0] = 0; d[1] = 0;
    wc = exchange(EC_CMD_FPRD, 0x1001, ESC_TYPE, d, 1, NULL);
    check("fixed-address identification read", wc == 1 && d[0] == 1);

    reset(); d[0] = 0x34; d[1] = 0x12;
    wc = exchange(EC_CMD_APWR, 0xffff, ESC_STATION_ADDRESS, d, 2, NULL);
    d[0] = d[1] = 0;
    wc += exchange(EC_CMD_FPRD, 0x1234, ESC_STATION_ADDRESS, d, 2, NULL);
    check("AP station assignment followed by FP read", wc == 2 && get16(d) == 0x1234);

    reset(); d[0] = 0x0c;
    wc = exchange(EC_CMD_FPWR, 0x1001, 0x0101, d, 1, NULL);
    d[0] = 0;
    wc += exchange(EC_CMD_FPRD, 0x1001, 0x0101, d, 1, NULL);
    check("port control write reads back", wc == 2 && d[0] == 0x0c);
    d[0] = d[1] = 0;
    wc = exchange(EC_CMD_FPRD, 0x1001, ESC_DL_STATUS, d, 2, NULL);
    check("closing P1 sets DL loop bit 10 while preserving link bit 5",
          wc == 1 && (get16(d) & 0x420) == 0x420);
    d[0] = 0;
    wc = exchange(EC_CMD_FPRD, 0x1002, ESC_TYPE, d, 1, NULL);
    check("slave downstream of closed P1 does not respond", wc == 0);
    d[0] = 0;
    wc = exchange(EC_CMD_BRD, 0, ESC_TYPE, d, 1, NULL);
    check("broadcast WKC counts only two reachable slaves", wc == 2);

    d[0] = 0;
    exchange(EC_CMD_FPWR, 0x1001, 0x0101, d, 1, NULL);
    d[0] = 0;
    wc = exchange(EC_CMD_FPRD, 0x1002, ESC_TYPE, d, 1, NULL);
    check("reopening P1 restores downstream response", wc == 1 && d[0] == 1);

    reset();
    check("disconnect physical cable", slave_set_downstream_link(&ctx, 1, false));
    check("cable disconnect updates both endpoints",
          !ctx.slaves[1].ports[1].link_up && !ctx.slaves[2].ports[0].link_up &&
          ctx.slaves[1].ports[1].loop_closed && ctx.slaves[2].ports[0].loop_closed);
    d[0] = 0;
    wc = exchange(EC_CMD_BRD, 0, ESC_TYPE, d, 1, NULL);
    check("physical disconnect reduces WKC", wc == 2);
    d[0] = EC_STATE_OP;
    wc = exchange(EC_CMD_FPWR, 0x1002, ESC_AL_CONTROL, d, 1, NULL);
    check("disconnected slave ignores writes and retains state",
          wc == 0 && ctx.slaves[2].state == EC_STATE_INIT);
    check("reconnect physical cable", slave_set_downstream_link(&ctx, 1, true));
    d[0] = 0;
    wc = exchange(EC_CMD_BRD, 0, ESC_TYPE, d, 1, NULL);
    check("physical reconnect restores WKC", wc == 3);
    check("invalid cable endpoint rejected", !slave_set_downstream_link(&ctx, 2, false));

    reset(); d[0] = 4; /* P1 auto-close */
    exchange(EC_CMD_FPWR, 0x1001, 0x0101, d, 1, NULL);
    slave_set_downstream_link(&ctx, 1, false);
    slave_set_downstream_link(&ctx, 1, true);
    check("auto-close stays latched after link returns", !ctx.slaves[2].reachable);
    d[0] = 4;
    exchange(EC_CMD_FPWR, 0x1001, 0x0101, d, 1, NULL);
    check("rewriting auto-close rearms forwarding", ctx.slaves[2].reachable);

    /* User example: S2 disconnect removes every slave S3..S6. */
    reset(); ctx.slave_count = 7;
    for (unsigned i = 3; i < 7; ++i) {
        slave_init(&ctx.slaves[i], i, false);
        ctx.slaves[i].station_address = 0x1000 + i;
    }
    slave_set_linear_topology(&ctx);
    slave_set_downstream_link(&ctx, 2, false);
    int all_missing = 1;
    for (unsigned i = 0; i < 7; ++i) {
        d[0] = 0;
        wc = exchange(EC_CMD_FPRD, 0x1000 + i, ESC_AL_STATUS, d, 1, NULL);
        if (wc != (i <= 2 ? 1u : 0u)) all_missing = 0;
    }
    check("S2 disconnect leaves S0..S2 responding and S3..S6 missing", all_missing);
    slave_set_downstream_link(&ctx, 2, true);
    d[0] = 0;
    wc = exchange(EC_CMD_BRD, 0, ESC_TYPE, d, 1, NULL);
    check("seven-slave chain recovers", wc == 7);

    reset_cu1128();
    check("CU1128 exposes three internal ESCs",
          ctx.slave_count == 15 && ctx.slaves[0].is_junction &&
          ctx.slaves[4].is_junction && ctx.slaves[11].is_junction);
    check("CU1128 follows external branches and P2 internal links",
          ctx.slaves[0].ports[3].connected_slave == 1 &&
          ctx.slaves[0].ports[2].connected_slave == 4 &&
          ctx.slaves[4].ports[3].connected_slave == 5 &&
          ctx.slaves[4].ports[1].connected_slave == 9 &&
          ctx.slaves[4].ports[2].connected_slave == 11 &&
          ctx.slaves[11].ports[3].connected_slave == 12);
    check("CU1128 ESI identity is applied to each junction ESC",
          sii_read_word(&ctx.slaves[0], 0x0008) == 2 &&
          sii_read_word(&ctx.slaves[0], 0x000a) == 0x5432 &&
          sii_read_word(&ctx.slaves[0], 0x000b) == 0x0468);

    d[0] = 0xc0; /* J0/P3 forced closed. */
    exchange(EC_CMD_FPWR, 0x1000, 0x0101, d, 1, NULL);
    d[0] = 0;
    wc = exchange(EC_CMD_BRD, 0, ESC_TYPE, d, 1, NULL);
    check("closing J0/P3 isolates only the three-motor branch", wc == 12);
    d[0] = 0;
    wc = exchange(EC_CMD_FPRD, 0x1001, ESC_TYPE, d, 1, NULL);
    check("first CU1128 branch no longer responds", wc == 0);
    d[0] = 0;
    wc = exchange(EC_CMD_FPRD, 0x1005, ESC_TYPE, d, 1, NULL);
    check("second CU1128 branch remains reachable", wc == 1);

    d[0] = 0xc0; /* J1/P3 forced closed. */
    exchange(EC_CMD_FPWR, 0x1004, 0x0101, d, 1, NULL);
    d[0] = 0;
    wc = exchange(EC_CMD_BRD, 0, ESC_TYPE, d, 1, NULL);
    check("closing J0/P3 and J4/P3 preserves P1 and the last branch", wc == 8);

    d[0] = 0x0c; /* J4/P1 forced closed while P3 returns to automatic. */
    exchange(EC_CMD_FPWR, 0x1004, 0x0101, d, 1, NULL);
    d[0] = 0;
    wc = exchange(EC_CMD_BRD, 0, ESC_TYPE, d, 1, NULL);
    check("J4/P1 independently isolates its two-motor branch", wc == 10);

    d[0] = 0xc0; /* J11/P3 forced closed. */
    exchange(EC_CMD_FPWR, 0x100b, 0x0101, d, 1, NULL);
    d[0] = 0;
    wc = exchange(EC_CMD_BRD, 0, ESC_TYPE, d, 1, NULL);
    check("last junction P3 isolates its three-motor branch", wc == 7);

    d[0] = 0;
    exchange(EC_CMD_FPWR, 0x1000, 0x0101, d, 1, NULL);
    exchange(EC_CMD_FPWR, 0x1004, 0x0101, d, 1, NULL);
    exchange(EC_CMD_FPWR, 0x100b, 0x0101, d, 1, NULL);
    d[0] = 0;
    wc = exchange(EC_CMD_BRD, 0, ESC_TYPE, d, 1, NULL);
    check("reopening CU1128 branches restores all ESCs", wc == 15);

    reset();
    uint8_t control[4] = {0, 0x0c, 0, 0};
    wc = exchange(EC_CMD_FPWR, 0x1001, ESC_DL_CONTROL, control, 4, NULL);
    check("wide DL Control write triggers port side effects", wc == 1 && !ctx.slaves[2].reachable);
    d[0] = d[1] = 0;
    wc = exchange(EC_CMD_FPRW, 0x1001, ESC_DL_CONTROL, d, 2, NULL);
    check("read/write reopens port and returns old control", wc == 3 && get16(d) == 0x0c00 && ctx.slaves[2].reachable);

    reset(); d[0] = 0xaa;
    exchange(EC_CMD_FPWR, 0x1001, ESC_TYPE, d, 1, NULL);
    d[0] = 0;
    exchange(EC_CMD_FPRD, 0x1001, ESC_TYPE, d, 1, NULL);
    check("ESC identification is read-only", d[0] == 1);

    reset(); d[0] = 0x55;
    exchange(EC_CMD_FPWR, 0x1001, ESC_STATION_ADDRESS + 1, d, 1, NULL);
    d[0] = d[1] = 0;
    wc = exchange(EC_CMD_FPRD, 0x5501, ESC_STATION_ADDRESS, d, 2, NULL);
    check("byte write updates station-address matching", wc == 1 && get16(d) == 0x5501);

    reset(); d[0] = EC_STATE_PREOP; d[1] = 0;
    wc = exchange(EC_CMD_FPRW, 0x1001, ESC_AL_CONTROL, d, 2, NULL);
    check("FPRW writes incoming data and returns old data",
          get16(d) == 0 && ctx.slaves[1].state == EC_STATE_PREOP);
    check("successful FPRW increments WKC by three", wc == 3);

    reset();
    ctx.slaves[0].esc[ESC_AL_STATUS] = EC_STATE_PREOP;
    ctx.slaves[1].esc[ESC_AL_STATUS] = EC_STATE_SAFEOP;
    ctx.slaves[2].esc[ESC_AL_STATUS] = EC_STATE_OP;
    d[0] = d[1] = 0;
    wc = exchange(EC_CMD_BRD, 0, ESC_AL_STATUS, d, 2, NULL);
    check("broadcast read ORs slave data", wc == 3 && get16(d) == 0x0e);

    reset(); d[0] = 0;
    wc = exchange(EC_CMD_APRD, 0xffff, ESC_TYPE, d, 1, &adp);
    check("auto-increment address advances at each traversed ESC",
          wc == 1 && d[0] == 1 && adp == 2);

    reset();
    uint8_t short_frame[18] = {0};
    short_frame[12] = 0x88; short_frame[13] = 0xa4;
    put16(short_frame + 14, 0x1020);
    check("truncated EtherCAT payload rejected",
          ec_process_frame(&ctx, short_frame, sizeof(short_frame)) == -1);

    printf("%u checks: %u passed, %u failed\n", checks, checks - failures, failures);
    return failures ? 1 : 0;
}
