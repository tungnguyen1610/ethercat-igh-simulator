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
io (unsigned slave, uint8_t cmd, uint16_t address, uint8_t *data, size_t len)
{
  uint8_t f[ECSIM_MAX_FRAME] = { 0 };
  f[12] = 0x88;
  f[13] = 0xa4;
  le16w (f + 14, 0x1000 | (12 + len));
  f[16] = cmd;
  le16w (f + 18, 0x1000 + slave);
  le16w (f + 20, address);
  le16w (f + 22, len);
  memcpy (f + 26, data, len);
  if (ec_process_frame (&ctx, f, 28 + len) != 1)
    return 0xffff;
  memcpy (data, f + 26, len);
  return le16r (f + 26 + len);
}

static void
configure (unsigned slave)
{
  uint8_t sm[16] = { 0 };
  for (unsigned i = 0; i < 2; ++i)
    {
      le16w (sm + 8 * i, ec_sms[i].start);
      le16w (sm + 8 * i + 2, ec_sms[i].size);
      sm[8 * i + 4] = ec_sms[i].control;
      sm[8 * i + 6] = 1;
    }
  CHECK ("configure mailbox SMs",
         io (slave, EC_CMD_FPWR, 0x0800, sm, 16) == 1);
  uint8_t state = EC_STATE_PREOP;
  CHECK ("PREOP", io (slave, EC_CMD_FPWR, ESC_AL_CONTROL, &state, 1) == 1);
}

static void
request (uint8_t *mb, uint8_t cmd, uint16_t index, uint8_t sub, uint32_t value)
{
  memset (mb, 0, 128);
  le16w (mb, 10);
  mb[5] = 0x33; /* CoE, mailbox counter 3 */
  le16w (mb + 6, 0x2000);
  mb[8] = cmd;
  le16w (mb + 9, index);
  mb[11] = sub;
  le32w (mb + 12, value);
}

static unsigned
transact (unsigned slave, uint8_t *mb)
{
  unsigned wc = io (slave, EC_CMD_FPWR, ec_sms[0].start, mb, 128);
  if (wc != 1)
    return wc;
  uint8_t status[8] = { 0 };
  CHECK ("mailbox full",
         io (slave, EC_CMD_FPRD, 0x0808, status, 8) == 1 && (status[5] & 8));
  memset (mb, 0, 128);
  wc = io (slave, EC_CMD_FPRD, ec_sms[1].start, mb, 128);
  CHECK ("mailbox counter", mb[5] == 0x33);
  return wc;
}

static void
abort_check (uint8_t cmd, uint16_t index, uint8_t sub, uint32_t value,
             uint32_t abort)
{
  uint8_t mb[128];
  request (mb, cmd, index, sub, value);
  CHECK ("abort transaction", transact (0, mb) == 1);
  CHECK ("SDO abort code", mb[8] == 0x80 && le32r (mb + 12) == abort);
}

int
main (void)
{
  CHECK ("init", ec_sim_init (&ctx, 7, false));
  for (unsigned i = 0; i < 7; ++i)
    {
      ctx.slaves[i].station_address = 0x1000 + i;
      le16w (ctx.slaves[i].esc + ESC_STATION_ADDRESS, 0x1000 + i);
    }
  CHECK ("ESI identity", ec_vendor == 0x5a65726f && ec_product == 0x00029252
                             && ec_revision == 1);
  CHECK ("selected PDO byte lengths",
         ec_sms[2].size == 16 && ec_sms[3].size == 16);
  CHECK ("selected maps", ec_rx_index == 0x1605 && ec_tx_index == 0x1a06);
  CHECK ("padding preserved",
         ec_rx_entries[6].index == 0 && ec_rx_entries[6].bits == 8);
  uint8_t mb[128];
  request (mb, 0x40, 0x6060, 0, 0);
  /* Configure SMs but retain INIT: mailbox access must fail. */
  configure (0);
  uint8_t state = EC_STATE_INIT;
  io (0, EC_CMD_FPWR, ESC_AL_CONTROL, &state, 1);
  CHECK ("INIT rejects mailbox",
         io (0, EC_CMD_FPWR, ec_sms[0].start, mb, 128) == 0);
  for (unsigned i = 0; i < 7; ++i)
    configure (i);
  for (unsigned i = 0; i < 7; ++i)
    {
      request (mb, 0x40, 0x6060, 0, 0);
      CHECK ("CST upload",
             transact (i, mb) == 1 && mb[8] == 0x4f && mb[12] == 10);
      request (mb, 0x2b, 0x6071, 0, (uint16_t)(-100 - (int)i));
      CHECK ("torque download", transact (i, mb) == 1 && mb[8] == 0x60);
      request (mb, 0x40, 0x6071, 0, 0);
      CHECK ("independent signed torque",
             transact (i, mb) == 1
                 && (int16_t)le16r (mb + 12) == -100 - (int)i);
      request (mb, 0x40, 0x1018, 4, 0);
      CHECK ("unique serial",
             transact (i, mb) == 1 && le32r (mb + 12) == 0x53494d01 + i);
    }
  request (mb, 0x40, 0x10f1, 0, 0);
  CHECK ("error settings subindex count",
         transact (0, mb) == 1 && mb[8] == 0x4f && mb[12] == 2);
  request (mb, 0x40, 0x10f1, 1, 0);
  CHECK ("error reaction default and width",
         transact (0, mb) == 1 && mb[8] == 0x43 && le32r (mb + 12) == 1);
  request (mb, 0x40, 0x10f1, 2, 0);
  CHECK ("sync error limit default and width",
         transact (0, mb) == 1 && mb[8] == 0x4b && le16r (mb + 12) == 4);
  request (mb, 0x2b, 0x10f1, 2, 0xffff);
  CHECK ("startup sync error limit download",
         transact (0, mb) == 1 && mb[8] == 0x60);
  request (mb, 0x40, 0x10f1, 2, 0);
  CHECK ("sync error limit readback",
         transact (0, mb) == 1 && mb[8] == 0x4b && le16r (mb + 12) == 0xffff);
  request (mb, 0x40, 0x10f1, 2, 0);
  CHECK ("sync error limit slave isolation",
         transact (1, mb) == 1 && le16r (mb + 12) == 4);
  request (mb, 0x23, 0x10f1, 1, 0x12345678);
  CHECK ("error reaction download", transact (0, mb) == 1 && mb[8] == 0x60);
  request (mb, 0x40, 0x10f1, 1, 0);
  CHECK ("error reaction readback",
         transact (0, mb) == 1 && le32r (mb + 12) == 0x12345678);
  abort_check (0x23, 0x10f1, 2, 1, 0x06070010);
  abort_check (0x2f, 0x10f1, 0, 0, 0x06010002);
  abort_check (0x40, 0x10f1, 3, 0, 0x06090011);
  request (mb, 0x2b, 0x10f1, 2, 0);
  CHECK ("zero sync error limit accepted",
         transact (0, mb) == 1 && mb[8] == 0x60);
  request (mb, 0x40, 0x1605, 1, 0);
  CHECK ("RX mapping entry",
         transact (0, mb) == 1 && le32r (mb + 12) == 0x607a0020);
  request (mb, 0x40, 0x1a06, 7, 0);
  CHECK ("TX mapping padding", transact (0, mb) == 1 && le32r (mb + 12) == 8);
  request (mb, 0x40, 0x1c12, 1, 0);
  CHECK ("RX assignment", transact (0, mb) == 1 && le16r (mb + 12) == 0x1605);
  request (mb, 0x40, 0x1c13, 1, 0);
  CHECK ("TX assignment", transact (0, mb) == 1 && le16r (mb + 12) == 0x1a06);
  request (mb, 0x40, 0x1008, 0, 0);
  CHECK ("normal string upload",
         transact (0, mb) == 1 && mb[8] == 0x41
             && le32r (mb + 12) == strlen ("Example CST drive simulator")
             && memcmp (mb + 16, "Example CST drive simulator",
                        strlen ("Example CST drive simulator"))
                    == 0);
  abort_check (0x40, 0x9999, 0, 0, 0x06020000);
  abort_check (0x40, 0x1018, 9, 0, 0x06090011);
  abort_check (0x23, 0x1018, 1, 0, 0x06010002);
  abort_check (0x23, 0x6071, 0, 1, 0x06070010);
  abort_check (0x2f, 0x6060, 0, 8, 0x06090030);
  abort_check (0x23, 0x1605, 1, 0, 0x06010002);
  abort_check (0x50, 0x1018, 0, 0, 0x06010000);
  /* Assignment updates require disabling first. */
  abort_check (0x2b, 0x1c12, 1, 0x1605, 0x08000022);
  request (mb, 0x2f, 0x1c12, 0, 0);
  CHECK ("disable assignment", transact (0, mb) == 1 && mb[8] == 0x60);
  request (mb, 0x2b, 0x1c12, 1, 0x1605);
  CHECK ("set assignment", transact (0, mb) == 1 && mb[8] == 0x60);
  request (mb, 0x2f, 0x1c12, 0, 1);
  CHECK ("enable assignment", transact (0, mb) == 1 && mb[8] == 0x60);
  /* A pending response cannot be overwritten and is consumed at the SM end. */
  request (mb, 0x40, 0x6060, 0, 0);
  CHECK ("queue response", io (0, EC_CMD_FPWR, ec_sms[0].start, mb, 128) == 1);
  CHECK ("reject overwrite",
         io (0, EC_CMD_FPWR, ec_sms[0].start, mb, 128) == 0);
  CHECK ("partial fetch retains full",
         io (0, EC_CMD_FPRD, ec_sms[1].start, mb, 16) == 1
             && ctx.slaves[0].mailbox.full);
  CHECK ("end fetch clears full",
         io (0, EC_CMD_FPRD, ec_sms[1].start + 16, mb, 112) == 1
             && !ctx.slaves[0].mailbox.full);
  CHECK ("empty fetch WKC zero",
         io (0, EC_CMD_FPRD, ec_sms[1].start, mb, 128) == 0);
  /* Unsupported protocol and malformed length produce bounded mailbox errors.
   */
  request (mb, 0x40, 0x6060, 0, 0);
  mb[5] = 4;
  io (0, EC_CMD_FPWR, ec_sms[0].start, mb, 128);
  io (0, EC_CMD_FPRD, ec_sms[1].start, mb, 128);
  CHECK ("unsupported mailbox protocol",
         (mb[5] & 15) == 0 && le16r (mb + 8) == 2);
  request (mb, 0x40, 0x6060, 0, 0);
  le16w (mb, 0xffff);
  io (0, EC_CMD_FPWR, ec_sms[0].start, mb, 128);
  io (0, EC_CMD_FPRD, ec_sms[1].start, mb, 128);
  CHECK ("malformed mailbox length", (mb[5] & 15) == 0 && le16r (mb + 8) == 8);
  request (mb, 0x40, 0x6060, 0, 0);
  le16w (mb + 6, 0x8000);
  mb[8] = 1;
  le16w (mb + 12, 1);
  CHECK ("SDO info list",
         transact (0, mb) == 1 && mb[8] == 2 && le16r (mb + 12) == 1);
  request (mb, 0x40, 0x6060, 0, 0);
  le16w (mb + 6, 0x8000);
  mb[8] = 3;
  le16w (mb + 12, 0x6071);
  CHECK ("SDO object description",
         transact (0, mb) == 1 && mb[8] == 4 && mb[17] == 7);
  request (mb, 0x40, 0x6060, 0, 0);
  le16w (mb + 6, 0x8000);
  mb[8] = 5;
  le16w (mb + 12, 0x6071);
  mb[14] = 0;
  mb[15] = 1;
  CHECK ("SDO entry description", transact (0, mb) == 1 && mb[8] == 6
                                      && le16r (mb + 16) == 3
                                      && le16r (mb + 18) == 16);
  /* SII reads return two consecutive words, not one word plus zero padding. */
  uint8_t eeprom[10] = { 0 };
  eeprom[1] = 1;
  le16w (eeprom + 2, 8);
  io (0, EC_CMD_FPWR, ESC_EEPROM_CONTROL, eeprom, 6);
  io (0, EC_CMD_FPRD, ESC_EEPROM_CONTROL, eeprom, 10);
  CHECK ("SII vendor 32-bit read", le32r (eeprom + 6) == ec_vendor);
  size_t word = 0x40;
  unsigned categories = 0;
  while (ctx.slaves[0].sii[word] != 0xffff && word < 254)
    {
      word += 2 + ctx.slaves[0].sii[word + 1];
      ++categories;
    }
  CHECK ("SII category lengths", word < 256 && categories == 5);
  /* Port faults also suppress mailbox transactions. */
  uint8_t close = 0x0c;
  io (2, EC_CMD_FPWR, 0x0101, &close, 1);
  request (mb, 0x40, 0x6060, 0, 0);
  CHECK ("downstream mailbox unreachable",
         io (3, EC_CMD_FPWR, ec_sms[0].start, mb, 128) == 0);
  close = 0;
  io (2, EC_CMD_FPWR, 0x0101, &close, 1);
  /* Honor relocated mailbox configuration instead of hard-coding ESI offsets.
   */
  uint8_t relocated[16] = { 0 };
  for (unsigned i = 0; i < 2; ++i)
    {
      le16w (relocated + 8 * i, 0x1800 + 128 * i);
      le16w (relocated + 8 * i + 2, 128);
      relocated[8 * i + 4] = ec_sms[i].control;
      relocated[8 * i + 6] = 1;
    }
  io (0, EC_CMD_FPWR, 0x0800, relocated, 16);
  request (mb, 0x40, 0x6060, 0, 0);
  CHECK ("relocated RX", io (0, EC_CMD_FPWR, 0x1800, mb, 128) == 1);
  CHECK ("relocated TX",
         io (0, EC_CMD_FPRD, 0x1880, mb, 128) == 1 && mb[12] == 10);
  /* INIT clears an outstanding response; PREOP cannot fetch stale data. */
  request (mb, 0x40, 0x6060, 0, 0);
  io (0, EC_CMD_FPWR, 0x1800, mb, 128);
  state = EC_STATE_INIT;
  io (0, EC_CMD_FPWR, ESC_AL_CONTROL, &state, 1);
  state = EC_STATE_PREOP;
  io (0, EC_CMD_FPWR, ESC_AL_CONTROL, &state, 1);
  CHECK ("INIT flushes response", io (0, EC_CMD_FPRD, 0x1880, mb, 128) == 0);
  relocated[6] = 0;
  io (0, EC_CMD_FPWR, 0x0800, relocated, 16);
  request (mb, 0x40, 0x6060, 0, 0);
  CHECK ("disabled SM rejects request",
         io (0, EC_CMD_FPWR, 0x1800, mb, 128) == 0);
  printf ("Mailbox/CoE: %u checks, %u failures\n", checks, failures);
  return failures ? 1 : 0;
}
