#include "ecsim/simulation.h"
#include "ecsim/bytes.h"
#include <stdio.h>
#include <string.h>

static bool
is_read (uint8_t c)
{
  return c == EC_CMD_APRD || c == EC_CMD_FPRD || c == EC_CMD_BRD
         || c == EC_CMD_LRD || c == EC_CMD_APRW || c == EC_CMD_FPRW
         || c == EC_CMD_BRW || c == EC_CMD_LRW;
}

static bool
is_write (uint8_t c)
{
  return c == EC_CMD_APWR || c == EC_CMD_FPWR || c == EC_CMD_BWR
         || c == EC_CMD_LWR || c == EC_CMD_APRW || c == EC_CMD_FPRW
         || c == EC_CMD_BRW || c == EC_CMD_LRW;
}

/* M2 keeps the TAP transport simple, but the bus model is explicit:
 * AP addressing selects a ring-positioned ESC; FP addressing selects the
 * station address assigned by IgH; broadcast accesses every present ESC.
 * The physical neighbor graph lives in topology/ports and is independent
 * from the addressing mechanism. */
static bool
targets_slave (const struct ec_sim_slave *s, uint8_t cmd, uint16_t adp)
{
  switch (cmd)
    {
    case EC_CMD_APRD:
    case EC_CMD_APWR:
    case EC_CMD_APRW:
      {
        return adp == 0;
      }

    case EC_CMD_FPRD:
    case EC_CMD_FPWR:
    case EC_CMD_FPRW:
      return adp == s->station_address;

    case EC_CMD_BRD:
    case EC_CMD_BWR:
    case EC_CMD_BRW:
      return true;

    default:
      return false;
    }
}

static unsigned
access_slave (struct ec_sim_slave *s, uint8_t cmd, uint16_t ado, uint8_t *data,
              size_t len)
{
  uint8_t incoming[ECSIM_MAX_FRAME], value[ECSIM_MAX_FRAME];
  if (len > sizeof (incoming))
    return 0;
  bool read = is_read (cmd), write = is_write (cmd);
  if (write)
    memcpy (incoming, data, len);
  bool read_ok = false, write_ok = false;
  if (read)
    {
      read_ok = slave_register_read (s, ado, value, len);
      if (!read_ok)
        { /* Preserve datagram bytes on a rejected read. */
        }
      else if (cmd == EC_CMD_BRD || cmd == EC_CMD_BRW)
        {
          for (size_t i = 0; i < len; ++i)
            data[i] |= value[i];
        }
      else
        memcpy (data, value, len);
    }
  if (write)
    write_ok = slave_register_write (s, ado, incoming, len);
  return (read_ok ? 1 : 0) + (write_ok ? (read ? 2 : 1) : 0);
}

int
ec_process_frame (struct ec_sim_context *ctx, uint8_t *frame, size_t frame_len)
{
  if (!ctx || !frame || ctx->slave_count > ECSIM_MAX_SLAVES || frame_len < 18)
    return 0;

  uint16_t ether_type = ((uint16_t)frame[12] << 8) | frame[13];
  if (ether_type != ECSIM_ETHERTYPE)
    return 0;

  uint16_t ecat_hdr = le16r (frame + 14);
  uint16_t payload_len = ecat_hdr & 0x07ffu;
  if ((size_t)payload_len + 16u > frame_len)
    return -1;

  /* Snapshot the route for the whole frame. Control changes affect the next
   * frame; this deliberately does not model bit-level switching timing. */
  uint64_t now = ec_monotonic_ns ();
  for (size_t i = 0; i < ctx->slave_count; ++i)
    {
      ctx->slaves[i].dc_now = now;
      ec_watchdog_tick (&ctx->slaves[i], now);
    }
  slave_refresh_bus (ctx);
  bool route[ECSIM_MAX_SLAVES];
  for (size_t i = 0; i < ctx->slave_count; ++i)
    route[i] = ctx->slaves[i].reachable;

  size_t off = 16;
  size_t end = 16 + payload_len;

  while (off + 12 <= end)
    {
      uint8_t cmd = frame[off];
      uint8_t idx = frame[off + 1];
      uint16_t adp = le16r (frame + off + 2);
      uint16_t ado = le16r (frame + off + 4);
      uint16_t dlen_flags = le16r (frame + off + 6);
      uint16_t dlen = dlen_flags & 0x07ffu;
      size_t data = off + 10;
      size_t wkc = data + dlen;

      if (wkc + 2 > end || dlen > ECSIM_MAX_FRAME)
        return -1;

      unsigned accessed = 0;
      int first = -1;

      bool increment = (cmd >= EC_CMD_APRD && cmd <= EC_CMD_APRW)
                       || (cmd >= EC_CMD_BRD && cmd <= EC_CMD_BRW);
      for (size_t i = 0; i < ctx->slave_count; ++i)
        {
          struct ec_sim_slave *s = &ctx->slaves[i];
          if (!route[i])
            continue;
          if (cmd >= EC_CMD_LRD && cmd <= EC_CMD_LRW)
            {
              accessed += ec_logical_access (
                  s, cmd, (uint32_t)adp | ((uint32_t)ado << 16), frame + data,
                  dlen);
              continue;
            }
          if (cmd == EC_CMD_ARMW || cmd == EC_CMD_FRMW)
            {
              bool selected
                  = cmd == EC_CMD_ARMW ? adp == 0 : adp == s->station_address;
              if (cmd == EC_CMD_ARMW)
                ++adp;
              if (selected)
                {
                  accessed += slave_register_read (s, ado, frame + data, dlen)
                                  ? 1
                                  : 0;
                }
              else
                {
                  accessed += slave_register_write (s, ado, frame + data, dlen)
                                  ? 1
                                  : 0;
                }
              continue;
            }
          bool target = targets_slave (s, cmd, adp);
          if (increment)
            ++adp;
          if (!target)
            continue;
          if (cmd == EC_CMD_FPRD && ado == ESC_AL_STATUS && s->drop_al_status)
            continue;
          if (first < 0)
            first = (int)i;
          accessed += access_slave (s, cmd, ado, frame + data, dlen);
        }
      if (increment || cmd == EC_CMD_ARMW)
        le16w (frame + off + 2, adp);

      uint16_t wc = le16r (frame + wkc);
      wc = (uint16_t)(wc + accessed);
      le16w (frame + wkc, wc);

      if (ctx->verbose)
        {
          fprintf (stderr,
                   "[ecsim] idx=%u cmd=0x%02x adp=0x%04x ado=0x%04x len=%u "
                   "target=%d count=%u WKC=%u\n",
                   idx, cmd, adp, ado, dlen, first, accessed, wc);
        }

      off = wkc + 2;
    }

  slave_refresh_bus (ctx);
  return 1;
}
