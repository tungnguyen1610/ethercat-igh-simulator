#include "ecsim/simulation.h"
#include "ecsim/profile.h"
#include "ecsim/bytes.h"
#include <stdio.h>
#include <string.h>

static struct ec_sim_context ctx;
static unsigned checks, failures;
#define CHECK(label, expr)                                                    \
  do                                                                          \
    {                                                                         \
      ++checks;                                                               \
      if (!(expr))                                                            \
        {                                                                     \
          ++failures;                                                         \
          printf ("FAIL %s\n", label);                                        \
        }                                                                     \
    }                                                                         \
  while (0)
static unsigned
io (uint8_t cmd, uint32_t address, uint8_t *data, size_t len)
{
  uint8_t f[ECSIM_MAX_FRAME] = { 0 };
  f[12] = 0x88;
  f[13] = 0xa4;
  le16w (f + 14, 0x1000 | (12 + len));
  f[16] = cmd;
  le32w (f + 18, address);
  le16w (f + 22, len);
  memcpy (f + 26, data, len);
  if (ec_process_frame (&ctx, f, 28 + len) != 1)
    return 0xffff;
  memcpy (data, f + 26, len);
  return le16r (f + 26 + len);
}
static unsigned
reg (unsigned slave, uint8_t cmd, uint16_t address, uint8_t *data, size_t len)
{
  return io (cmd, 0x1000u + slave + ((uint32_t)address << 16), data, len);
}
static void
state (unsigned slave, uint8_t value)
{
  CHECK ("AL request",
         reg (slave, EC_CMD_FPWR, ESC_AL_CONTROL, &value, 1) == 1);
  uint8_t result[2] = { 0 };
  CHECK ("AL status", reg (slave, EC_CMD_FPRD, ESC_AL_STATUS, result, 2) == 1
                          && result[0] == value);
}
int
main (void)
{
  CHECK ("init", ec_sim_init (&ctx, 3, false));
  CHECK ("F0 layout", ec_rx_index == 0x1605 && ec_tx_index == 0x1a06
                          && ec_rx_count == 7 && ec_tx_count == 7
                          && ec_sms[2].size == 16 && ec_sms[3].size == 16);
  for (unsigned i = 0; i < 3; ++i)
    {
      ctx.slaves[i].station_address = 0x1000 + i;
      uint8_t base[10] = { 0 };
      CHECK ("FMMU and DC discovery", reg (i, EC_CMD_FPRD, 0, base, 10) == 1
                                          && base[4] == 4
                                          && (base[8] & 12) == 12);
      CHECK ("DC time loop and SYNC capability",
             reg (i, EC_CMD_FPRD, 0x0141, base, 1) == 1
                 && (base[0] & 0x0d) == 0x05);
      state (i, EC_STATE_PREOP);
      uint8_t sm[32] = { 0 }, fmmu[32] = { 0 };
      for (unsigned n = 0; n < 4; ++n)
        {
          le16w (sm + 8 * n, ec_sms[n].start);
          le16w (sm + 8 * n + 2, ec_sms[n].size);
          sm[8 * n + 4] = ec_sms[n].control;
          sm[8 * n + 6] = 1;
        }
      CHECK ("SM configuration", reg (i, EC_CMD_FPWR, 0x0800, sm, 32) == 1);
      for (unsigned n = 0; n < 2; ++n)
        {
          uint8_t *r = fmmu + 16 * n;
          le32w (r, 0x10000 + 32 * i + 16 * n);
          le16w (r + 4, 16);
          r[7] = 7;
          le16w (r + 8, ec_sms[n + 2].start);
          r[11] = n ? 1 : 2;
          r[12] = 1;
        }
      CHECK ("FMMU configuration",
             reg (i, EC_CMD_FPWR, 0x0600, fmmu, 32) == 1);
      uint8_t dc[8] = { 0 };
      le32w (dc, 1000000);
      CHECK ("DC cycle", reg (i, EC_CMD_FPWR, 0x09a0, dc, 8) == 1);
      le64w (dc, UINT64_C (900000000000));
      CHECK ("DC offset", reg (i, EC_CMD_FPWR, 0x0920, dc, 8) == 1);
      CHECK ("DC start", reg (i, EC_CMD_FPWR, 0x0990, dc, 8) == 1);
      le16w (dc, 0x0300);
      CHECK ("DC activation", reg (i, EC_CMD_FPWR, 0x0980, dc, 2) == 1);
      memset (dc, 0xff, 4);
      CHECK ("ideal DC synchrony",
             reg (i, EC_CMD_FPRD, 0x092c, dc, 4) == 1 && le32r (dc) == 0);
      state (i, EC_STATE_SAFEOP);
    }
  uint8_t capture = 0;
  CHECK ("DC timestamp capture",
         io (EC_CMD_BWR, 0x09000000, &capture, 1) == 3);
  uint32_t accumulated = 0;
  for (unsigned i = 0; i < 3; ++i)
    {
      struct ec_sim_slave *slave = &ctx.slaves[i];
      uint32_t ingress = le32r (slave->esc + 0x0900);
      uint32_t roundtrip = le32r (slave->esc + 0x0904) - ingress;
      CHECK ("DC downstream roundtrip", roundtrip == (2 - i) * 200);
      CHECK ("DC local receive latch",
             le64r (slave->esc + 0x0918) == slave->dc_now + i * 100);
      if (i)
        {
          struct ec_sim_slave *parent = &ctx.slaves[i - 1];
          uint32_t parent_roundtrip
              = le32r (parent->esc + 0x0904) - le32r (parent->esc + 0x0900);
          CHECK ("DC master delay validation", parent_roundtrip > roundtrip);
          accumulated += (parent_roundtrip - roundtrip) / 2;
        }
      CHECK ("DC accumulated one-way delay", accumulated == i * 100);
    }
  /* Capture arithmetic remains valid across the 32-bit port-time wrap. */
  ctx.slaves[0].dc_now = UINT64_C (0xfffffff0);
  ec_dc_written (&ctx.slaves[0], 0x0900, 1);
  CHECK ("DC port wrap", (uint32_t)(le32r (ctx.slaves[0].esc + 0x0904)
                                    - le32r (ctx.slaves[0].esc + 0x0900))
                             == 400);
  uint8_t data[96] = { 0 };
  le16w (data + 8, 123);
  CHECK ("SAFEOP LRW WKC", io (EC_CMD_LRW, 0x10000, data, 96) == 9);
  CHECK ("SAFEOP outputs not applied",
         le16r (ec_od_find (&ctx.slaves[0], 0x6071, 0)->data) == 0);
  CHECK ("SAFEOP input statusword", le16r (data + 18) == 0x40);
  for (unsigned i = 0; i < 3; ++i)
    state (i, EC_STATE_OP);
  le16w (data + 8, 123);
  le16w (data + 40, 456);
  le16w (data + 72, 789);
  CHECK ("OP LRW WKC", io (EC_CMD_LRW, 0x10000, data, 96) == 9);
  CHECK ("separate slave outputs",
         le16r (ec_od_find (&ctx.slaves[0], 0x6071, 0)->data) == 123
             && le16r (ec_od_find (&ctx.slaves[1], 0x6071, 0)->data) == 456
             && le16r (ec_od_find (&ctx.slaves[2], 0x6071, 0)->data) == 789);
  CHECK ("LRD WKC", io (EC_CMD_LRD, 0x10000, data, 96) == 3);
  CHECK ("LWR WKC", io (EC_CMD_LWR, 0x10000, data, 96) == 3);
  CHECK ("unmapped address", io (EC_CMD_LRW, 0x20000, data, 96) == 0);
  CHECK ("partial mapping", io (EC_CMD_LWR, 0x10008, data, 1) == 1);
  ctx.slaves[0].esc[0x060c] = 0;
  CHECK ("disabled output FMMU", io (EC_CMD_LRW, 0x10000, data, 96) == 7);
  ctx.slaves[0].esc[0x060c] = 1;
  ctx.slaves[0].esc[0x081f] = 1;
  CHECK ("disabled input SM", io (EC_CMD_LRW, 0x10000, data, 96) == 8);
  ctx.slaves[0].esc[0x081f] = 0;
  /* Both directions may occupy the same logical range. */
  le32w (ctx.slaves[0].esc + 0x0610, 0x10000);
  memset (data, 0, 16);
  le16w (data + 8, 321);
  CHECK ("overlapping LRW",
         io (EC_CMD_LRW, 0x10000, data, 16) == 3 && le16r (data + 2) == 0x40
             && le16r (ec_od_find (&ctx.slaves[0], 0x6071, 0)->data) == 321);
  /* Bit-offset mapping preserves bits outside the mapped interval. */
  ctx.slaves[0].esc[0x060c] = 0;
  uint8_t *r = ctx.slaves[0].esc + 0x0610;
  le16w (r + 4, 1);
  r[6] = 2;
  r[7] = 5;
  le16w (r + 8, 0x1402);
  r[10] = 4;
  data[0] = 0xc3;
  CHECK ("bit mapping",
         io (EC_CMD_LRD, 0x10000, data, 1) == 1 && data[0] == 0xd3);
  le16w (r + 8, 0xffff);
  le16w (r + 4, 16);
  CHECK ("invalid physical range", io (EC_CMD_LRD, 0x10000, data, 16) == 0);
  uint8_t clock[8] = { 0 };
  CHECK ("DC read", reg (0, EC_CMD_FPRD, 0x0910, clock, 8) == 1);
  uint64_t before = le64r (clock);
  CHECK ("advancing DC clock", reg (0, EC_CMD_FPRD, 0x0910, clock, 8) == 1
                                   && le64r (clock) >= before);
  CHECK ("FRMW reference and followers",
         io (EC_CMD_FRMW, 0x09101000, clock, 8) == 3);
  CHECK ("FRMW clock equality", le64r (ctx.slaves[0].esc + 0x0910)
                                    == le64r (ctx.slaves[2].esc + 0x0910));
  CHECK ("FRMW unmatched stations write",
         io (EC_CMD_FRMW, 0x09101111, clock, 8) == 3);
  CHECK ("ARMW selected read, others write",
         io (EC_CMD_ARMW, 0x0910ffff, clock, 8) == 3);
  CHECK ("ARMW clock equality", le64r (ctx.slaves[1].esc + 0x0910)
                                    == le64r (ctx.slaves[2].esc + 0x0910));
  struct ec_sim_slave *s = &ctx.slaves[0];
  s->dc_now = UINT64_C (0x1fffffff0);
  s->dc_adjust = 0;
  le64w (s->esc + 0x0920, 0);
  le32w (clock, 0x20);
  slave_register_write (s, 0x0910, clock, 4);
  CHECK ("32-bit clock rollover",
         le64r (s->esc + 0x0910) == UINT64_C (0x200000020));
  le32w (clock, 0xfffffff0);
  slave_register_write (s, 0x0910, clock, 4);
  CHECK ("negative clock correction",
         le64r (s->esc + 0x0910) == UINT64_C (0x1fffffff0));
  uint8_t close = 0x0c;
  reg (0, EC_CMD_FPWR, 0x0101, &close, 1);
  CHECK ("DC follows topology", io (EC_CMD_FRMW, 0x09101000, clock, 8) == 1);
  CHECK ("DC shortened-route capture",
         io (EC_CMD_BWR, 0x09000000, &capture, 1) == 1);
  CHECK ("DC shortened-route roundtrip",
         le32r (ctx.slaves[0].esc + 0x0904)
             == le32r (ctx.slaves[0].esc + 0x0900));
  printf ("%u checks, %u failures\n", checks, failures);
  return failures ? 1 : 0;
}
