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
static void
on_sig (int sig)
{
  (void)sig;
  stop_flag = 1;
}

static void
usage (const char *p)
{
  fprintf (
      stderr,
      "Usage: %s [-i tap-name] [-n motors] [--topology FILE] [-w ms] [-v]\n",
      p);
  fprintf (stderr, "  -i NAME   TAP interface (default: %s)\n",
           ECSIM_TAP_DEFAULT);
  fprintf (stderr, "  -n N      number of motors (1..%d, default: 7)\n",
           ECSIM_MAX_SLAVES);
  fprintf (
      stderr,
      "  -j NAME   three-esc selects its fixed 3-ESC/12-motor topology\n");
  fprintf (stderr,
           "  -w MS     opt-in SM2 output watchdog (0=off, max 60000)\n");
  fprintf (stderr, "  -v        verbose EtherCAT datagram logging\n");
}

static void
dump_topology (const struct ec_sim_context *ctx)
{
  const int port_order[] = { 0, 3, 1, 2 };
  fprintf (stderr, "\nPort connections (by slave position)\n");
  fprintf (stderr, "%3s  %-8s  %6s  %6s  %6s  %6s\n", "Pos", "Device", "P0",
           "P3", "P1", "P2");
  for (size_t i = 0; i < ctx->slave_count; ++i)
    {
      const struct ec_sim_slave *s = &ctx->slaves[i];
      fprintf (stderr, "%3zu  %-8s", i, s->is_junction ? "Junction" : "Drive");
      for (size_t p = 0; p < 4; ++p)
        {
          int port = port_order[p];
          int neighbor = s->ports[port].connected_slave;
          if (neighbor >= 0)
            fprintf (stderr, "  %6d", neighbor);
          else
            fprintf (stderr, "  %6s", i == 0 && port == 0 ? "Master" : "-");
        }
      fputc ('\n', stderr);
    }
  fprintf (stderr, "\n");
}

int
main (int argc, char **argv)
{
  const char *ifname = ECSIM_TAP_DEFAULT;
  bool verbose = false;
  size_t slave_count = 7;
  bool slave_count_set = false;
  const char *file = NULL;
  const char *junction = NULL;
  unsigned long watchdog_ms = 0;
  int c;

  static const struct option long_options[]
      = { { "topology", required_argument, NULL, 't' },
          { "junction", required_argument, NULL, 'j' },
          { NULL, 0, NULL, 0 } };
  while ((c = getopt_long (argc, argv, "i:n:w:j:vh", long_options, NULL))
         != -1)
    {
      switch (c)
        {
        case 'i':
          ifname = optarg;
          break;
        case 'n':
          {
            char *end = NULL;
            unsigned long n = strtoul (optarg, &end, 10);
            if (*optarg == '\0' || *end != '\0' || n == 0
                || n > ECSIM_MAX_SLAVES)
              {
                fprintf (stderr, "Invalid slave count: %s\n", optarg);
                return 2;
              }
            slave_count = (size_t)n;
            slave_count_set = true;
            break;
          }
        case 'w':
          {
            char *end;
            errno = 0;
            watchdog_ms = strtoul (optarg, &end, 10);
            if (errno || !*optarg || *end || watchdog_ms > 60000)
              {
                fprintf (stderr, "Invalid watchdog milliseconds: %s\n",
                         optarg);
                return 2;
              }
            break;
          }
        case 't':
          file = optarg;
          break;
        case 'j':
          if (strcmp (optarg, "three-esc") != 0
              && strcmp (optarg, "CU1128") != 0)
            {
              fprintf (stderr, "Unsupported junction profile: %s\n", optarg);
              return 2;
            }
          junction = optarg;
          break;
        case 'v':
          verbose = true;
          break;
        case 'h':
          usage (argv[0]);
          return 0;
        default:
          usage (argv[0]);
          return 2;
        }
    }

  signal (SIGINT, on_sig);
  signal (SIGTERM, on_sig);

  struct ec_sim_context ctx;
  if (junction && slave_count_set && slave_count != 12)
    {
      fprintf (stderr, "Junction topology requires exactly 12 motors\n");
      return 2;
    }
  if (junction)
    slave_count = 12;
  if (file && (junction || slave_count_set))
    {
      fprintf (
          stderr,
          "--topology specifies the entire bus; omit -n and --junction\n");
      return 2;
    }
  bool initialized = file       ? ec_sim_load_topology (&ctx, file, verbose)
                     : junction ? ec_sim_init_cu1128 (&ctx, verbose)
                                : ec_sim_init (&ctx, slave_count, verbose);
  if (!initialized)
    {
      if (file)
        return 2; /* The XML loader reports the file-specific error. */
      fprintf (stderr, "Invalid topology: %zu motors%s\n", slave_count,
               junction ? " with junction" : "");
      return 2;
    }

  int fd;
  int rc = tap_open (ifname, &fd);
  if (rc < 0)
    {
      fprintf (stderr, "Cannot open TAP %s: %s\n", ifname, strerror (-rc));
      return 1;
    }

  rc = tap_set_up (ifname);
  if (rc < 0)
    {
      fprintf (stderr, "Cannot bring %s up: %s\n", ifname, strerror (-rc));
      close (fd);
      return 1;
    }

  for (size_t i = 0; i < ctx.slave_count; ++i)
    ctx.slaves[i].watchdog_ns = (uint64_t)watchdog_ms * 1000000;
  fprintf (stderr, "Output watchdog experiment: %lu ms (0=off)\n",
           watchdog_ms);
  fprintf (stderr, "EC simulator M2 started on %s\n", ifname);
  fprintf (stderr, "Virtual ESCs: %zu\n", ctx.slave_count);
  fprintf (stderr,
           "Station addresses are assigned by IgH APWR during scan.\n");

  for (size_t i = 0; i < ctx.slave_count; ++i)
    {
      const struct ec_sim_slave *s = &ctx.slaves[i];
      uint32_t vendor = (uint32_t)sii_read_word (s, 0x0008)
                        | ((uint32_t)sii_read_word (s, 0x0009) << 16);
      uint32_t product = (uint32_t)sii_read_word (s, 0x000A)
                         | ((uint32_t)sii_read_word (s, 0x000B) << 16);
      fprintf (stderr, "  S%zu: vendor=0x%08x product=0x%08x\n", i,
               (unsigned)vendor, (unsigned)product);
    }

  dump_topology (&ctx);
  uint8_t frame[ECSIM_MAX_FRAME];
  while (!stop_flag)
    {
      struct pollfd input = { .fd = fd, .events = POLLIN };
      int ready = poll (&input, 1, watchdog_ms ? 1 : 100);
      uint64_t now = ec_monotonic_ns ();
      for (size_t i = 0; i < ctx.slave_count; ++i)
        ec_watchdog_tick (&ctx.slaves[i], now);
      if (ready < 0)
        {
          if (errno == EINTR)
            continue;
          fprintf (stderr, "TAP poll failed: %s\n", strerror (errno));
          break;
        }
      if (!ready)
        continue;
      if (!(input.revents & POLLIN))
        break;
      int n = tap_read (fd, frame, sizeof (frame));
      if (n < 0)
        {
          if (n == -EINTR)
            continue;
          fprintf (stderr, "TAP read failed: %s\n", strerror (-n));
          break;
        }
      if (n == 0)
        continue;

      int processed = ec_process_frame (&ctx, frame, (size_t)n);
      if (processed > 0 && tap_write (fd, frame, (size_t)n) < 0)
        {
          fprintf (stderr, "TAP write failed\n");
          break;
        }

      for (size_t i = 0; i < ctx.slave_count; ++i)
        slave_tick (&ctx.slaves[i]);
    }

  close (fd);
  fprintf (stderr, "EC simulator stopped.\n");
  return 0;
}
