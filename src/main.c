#define _GNU_SOURCE
#include "ecsim.h"
#include <errno.h>
#include <getopt.h>
#include <signal.h>
#include <poll.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>


static volatile sig_atomic_t stop_flag;
static void on_sig(int sig) { (void)sig; stop_flag = 1; }

static void usage(const char *p)
{
    fprintf(stderr, "Usage: %s [-i tap-name] [-n slaves] [-v]\n", p);
    fprintf(stderr, "  -i NAME   TAP interface (default: %s)\n", ECSIM_TAP_DEFAULT);
    fprintf(stderr, "  -n N      number of virtual slaves (1..%d, default: 7)\n",
            ECSIM_MAX_SLAVES);
    fprintf(stderr, "  -v        verbose EtherCAT datagram logging\n");
}

static void dump_topology(const struct ec_sim_context *ctx)
{
    fprintf(stderr, "\nVirtual topology: LINEAR\n");
    fprintf(stderr, "Master -> S0 -> S1 -> ... -> S%zu\n", ctx->slave_count - 1);
    fprintf(stderr, "\n");

    for (size_t i = 0; i < ctx->slave_count; ++i) {
        const struct ec_sim_slave *s = &ctx->slaves[i];
        fprintf(stderr,
                "S%zu: P0{link=%d loop_closed=%d next=%d} "
                "P1{link=%d loop_closed=%d next=%d} P2{link=%d} P3{link=%d}\n",
                i,
                s->ports[0].link_up, s->ports[0].loop_closed,
                s->ports[0].connected_slave,
                s->ports[1].link_up, s->ports[1].loop_closed,
                s->ports[1].connected_slave,
                s->ports[2].link_up, s->ports[3].link_up);
    }
    fprintf(stderr, "\n");
}

int main(int argc, char **argv)
{
    const char *ifname = ECSIM_TAP_DEFAULT;
    bool verbose = false;
    size_t slave_count = 7;
    int c;

    while ((c = getopt(argc, argv, "i:n:vh")) != -1) {
        switch (c) {
        case 'i':
            ifname = optarg;
            break;
        case 'n': {
            char *end = NULL;
            unsigned long n = strtoul(optarg, &end, 10);
            if (*optarg == '\0' || *end != '\0' || n == 0 || n > ECSIM_MAX_SLAVES) {
                fprintf(stderr, "Invalid slave count: %s\n", optarg);
                return 2;
            }
            slave_count = (size_t)n;
            break;
        }
        case 'v':
            verbose = true;
            break;
        case 'h':
            usage(argv[0]);
            return 0;
        default:
            usage(argv[0]);
            return 2;
        }
    }

    signal(SIGINT, on_sig);
    signal(SIGTERM, on_sig);

    int fd;
    int rc = tap_open(ifname, &fd);
    if (rc < 0) {
        fprintf(stderr, "Cannot open TAP %s: %s\n", ifname, strerror(-rc));
        return 1;
    }

    rc = tap_set_up(ifname);
    if (rc < 0) {
        fprintf(stderr, "Cannot bring %s up: %s\n", ifname, strerror(-rc));
        close(fd);
        return 1;
    }

    struct ec_sim_context ctx;
    if (!ec_sim_init(&ctx, slave_count, verbose)) return 2;

    fprintf(stderr, "EC simulator M2 started on %s\n", ifname);
    fprintf(stderr, "Virtual slaves: %zu\n", slave_count);
    fprintf(stderr, "Station addresses are assigned by IgH APWR during scan.\n");

    for (size_t i = 0; i < slave_count; ++i) {
        const struct ec_sim_slave *s = &ctx.slaves[i];
        uint32_t vendor = (uint32_t)sii_read_word(s, 0x0008) |
                          ((uint32_t)sii_read_word(s, 0x0009) << 16);
        uint32_t product = (uint32_t)sii_read_word(s, 0x000A) |
                           ((uint32_t)sii_read_word(s, 0x000B) << 16);
        fprintf(stderr, "  S%zu: vendor=0x%08x product=0x%08x\n",
                i, (unsigned)vendor, (unsigned)product);
    }

    dump_topology(&ctx);
    uint8_t frame[ECSIM_MAX_FRAME];
    while (!stop_flag) {
        struct pollfd input = { .fd = fd, .events = POLLIN };
        int ready = poll(&input, 1, 100);
        if (ready < 0) {
            if (errno == EINTR) continue;
            fprintf(stderr, "TAP poll failed: %s\n", strerror(errno));
            break;
        }
        if (!ready) continue;
        if (!(input.revents & POLLIN)) break;
        int n = tap_read(fd, frame, sizeof(frame));
        if (n < 0) {
            if (n == -EINTR) continue;
            fprintf(stderr, "TAP read failed: %s\n", strerror(-n));
            break;
        }
        if (n == 0) continue;

        int processed = ec_process_frame(&ctx, frame, (size_t)n);
        if (processed > 0 && tap_write(fd, frame, (size_t)n) < 0) {
            fprintf(stderr, "TAP write failed\n");
            break;
        }

        for (size_t i = 0; i < ctx.slave_count; ++i)
            slave_tick(&ctx.slaves[i]);
    }

    close(fd);
    fprintf(stderr, "EC simulator stopped.\n");
    return 0;
}
