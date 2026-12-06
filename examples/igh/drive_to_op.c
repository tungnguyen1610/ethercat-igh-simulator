/* Opt-in IgH application: only run against an isolated simulator master. */
#define _POSIX_C_SOURCE 200809L
#include <ecrt.h>
#include <stdio.h>
#include <stdlib.h>
#include <time.h>
#include <string.h>
#include "ecsim/simulation.h"

static uint64_t
now_ns (void)
{
  struct timespec t;
  clock_gettime (CLOCK_MONOTONIC, &t);
  return (uint64_t)t.tv_sec * 1000000000u + t.tv_nsec;
}

int
main (int argc, char **argv)
{
  static struct ec_sim_context bus;
  if (argc == 3 && !strcmp (argv[1], "--topology"))
    {
      if (!ec_sim_load_topology (&bus, argv[2], false))
        return 2;
    }
  else
    {
      char *end;
      unsigned long n = argc == 2 ? strtoul (argv[1], &end, 10) : 7;
      if (argc > 2 || (argc == 2 && (!*argv[1] || *end))
          || !ec_sim_init (&bus, n, false))
        {
          fprintf (stderr, "Usage: %s [--topology FILE | drive-count]\n",
                   argv[0]);
          return 2;
        }
    }
  size_t count = bus.slave_count, drives = 0;
  for (size_t i = 0; i < count; ++i)
    drives += !bus.slaves[i].is_junction;
  if (!drives)
    {
      fprintf (stderr, "The cyclic example needs a drive with process data\n");
      return 2;
    }
  ec_master_t *master = ecrt_request_master (0);
  if (!master)
    return 2;
  int result = 1;
  ec_master_info_t info;
  if (ecrt_master (master, &info) || info.slave_count != count)
    {
      fprintf (stderr, "Expected exactly %zu simulator slaves\n", count);
      goto done;
    }
  for (unsigned i = 0; i < count; ++i)
    {
      ec_slave_info_t si;
      if (ecrt_master_get_slave (master, i, &si)
          || si.vendor_id != bus.slaves[i].vendor
          || si.revision_number != bus.slaves[i].revision
          || si.product_code != bus.slaves[i].product
          || si.serial_number != 0x53494d01u + i)
        {
          fprintf (stderr, "S%u is not the expected simulator identity\n", i);
          goto done;
        }
    }
  ec_domain_t *domain = ecrt_master_create_domain (master);
  if (!domain)
    goto done;
  ec_slave_config_t *configs[ECSIM_MAX_SLAVES];
  for (unsigned i = 0; i < count; ++i)
    {
      const struct ec_sim_slave *s = &bus.slaves[i];
      configs[i]
          = ecrt_master_slave_config (master, 0, i, s->vendor, s->product);
      if (!configs[i])
        goto done;
      if (s->is_junction)
        continue;
      ec_pdo_entry_info_t entries[2][8];
      ec_pdo_info_t pdos[2];
      for (unsigned d = 0; d < 2; ++d)
        {
          for (size_t j = 0; j < s->entry_count[d]; ++j)
            {
              const struct ec_pdo_entry *p = &s->entries[d][j];
              entries[d][j]
                  = (ec_pdo_entry_info_t){ p->index, p->sub, p->bits };
            }
          pdos[d] = (ec_pdo_info_t){ s->map_index[d], s->entry_count[d],
                                     entries[d] };
        }
      ec_sync_info_t syncs[]
          = { { 0, EC_DIR_OUTPUT, 0, NULL, EC_WD_ENABLE },
              { 1, EC_DIR_INPUT, 0, NULL, EC_WD_ENABLE },
              { 2, EC_DIR_OUTPUT, 1, pdos, EC_WD_ENABLE },
              { 3, EC_DIR_INPUT, 1, pdos + 1, EC_WD_ENABLE },
              { .index = 0xff } };
      if (ecrt_slave_config_pdos (configs[i], EC_END, syncs)
          || ecrt_slave_config_sdo16 (configs[i], 0x10f1, 2, 4)
          || ecrt_slave_config_dc (configs[i], 0x0300, 1000000, 0, 0, 0))
        goto done;
      for (unsigned d = 0; d < 2; ++d)
        {
          for (size_t j = 0; j < s->entry_count[d]; ++j)
            {
              const struct ec_pdo_entry *p = &s->entries[d][j];
              if (p->index
                  && ecrt_slave_config_reg_pdo_entry (configs[i], p->index,
                                                      p->sub, domain, NULL)
                         < 0)
                goto done;
            }
        }
    }
  ecrt_master_application_time (master, now_ns ());
  if (ecrt_master_activate (master))
    goto done;
  if (!ecrt_domain_data (domain))
    goto done;
  uint64_t deadline = now_ns () + UINT64_C (30000000000);
  unsigned stable = 0;
  while (now_ns () < deadline)
    {
      ecrt_master_receive (master);
      ecrt_domain_process (domain);
      ec_domain_state_t ds;
      ecrt_domain_state (domain, &ds);
      int all_op
          = ds.wc_state == EC_WC_COMPLETE && ds.working_counter == 3 * drives;
      for (unsigned i = 0; i < count; ++i)
        {
          ec_slave_config_state_t ss;
          ecrt_slave_config_state (configs[i], &ss);
          all_op &= ss.online && ss.operational && ss.al_state == 8;
        }
      stable = all_op ? stable + 1 : 0;
      if (stable == 100)
        {
          printf ("PASS: %zu slaves OP, WKC %u, DC enabled (100 consecutive "
                  "cycles)\n",
                  count, ds.working_counter);
          result = 0;
          break;
        }
      ecrt_master_application_time (master, now_ns ());
      ecrt_master_sync_reference_clock (master);
      ecrt_master_sync_slave_clocks (master);
      ecrt_domain_queue (domain);
      ecrt_master_send (master);
      struct timespec delay = { 0, 1000000 };
      nanosleep (&delay, NULL);
    }
  if (result)
    fprintf (stderr, "FAIL: OP/complete WKC not reached within 30 seconds\n");
done:
  ecrt_release_master (master);
  return result;
}
