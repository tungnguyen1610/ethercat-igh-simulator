#define _POSIX_C_SOURCE 200809L
#include "ecsim/simulation.h"
#include "ecsim/bytes.h"
#include <time.h>

uint64_t
ec_monotonic_ns (void)
{
  struct timespec t;
  clock_gettime (CLOCK_MONOTONIC, &t);
  return (uint64_t)t.tv_sec * 1000000000u + (uint64_t)t.tv_nsec;
}

void
ec_dc_refresh (struct ec_sim_slave *s)
{
  le64w (s->esc + 0x0910, s->dc_now + s->dc_adjust + le64r (s->esc + 0x0920));
  /* Ideal software clock: no oscillator drift; capture delays are synthetic.
   */
  le32w (s->esc + 0x092c, 0);
}

void
ec_dc_written (struct ec_sim_slave *s, uint16_t address, size_t len)
{
  if (address == 0x0900 && len)
    {
      /* P0 ingress, P1 downstream return in the supported linear topology.
       * Local receive time includes the same forward delay as port 0, so
       * offset initialization does not introduce a spurious clock offset. */
      uint64_t received = s->dc_now + s->dc_rx_delay;
      for (unsigned p = 0; p < 4; ++p)
        le32w (s->esc + 0x0900 + 4 * p, (uint32_t)received);
      le32w (s->esc + 0x0904, (uint32_t)(received + s->dc_return_delay));
      le64w (s->esc + 0x0918, received);
    }
  if (address == 0x0910 && (len == 4 || len == 8))
    {
      uint64_t current = s->dc_now + s->dc_adjust + le64r (s->esc + 0x0920);
      if (len == 8)
        s->dc_adjust += le64r (s->esc + 0x0910) - current;
      else
        {
          uint32_t delta = le32r (s->esc + 0x0910) - (uint32_t)current;
          /* Nearest signed 32-bit correction, including low-word rollover. */
          s->dc_adjust += delta & 0x80000000u
                              ? (uint64_t)delta - (UINT64_C (1) << 32)
                              : delta;
        }
    }
  ec_dc_refresh (s);
}
