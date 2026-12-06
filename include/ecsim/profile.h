#ifndef ECSIM_PROFILE_H
#define ECSIM_PROFILE_H
#include <stdint.h>
#include <stddef.h>
struct ec_pdo_entry
{
  uint16_t index;
  uint8_t sub, bits;
  uint16_t type;
  const char *name;
};
struct ec_sm_profile
{
  uint16_t start, size;
  uint8_t control;
};
extern const uint32_t ec_vendor, ec_product, ec_revision;
extern const uint32_t ec_junction_vendor, ec_junction_product,
    ec_junction_revision;
extern const struct ec_sm_profile ec_sms[4];
extern const struct ec_pdo_entry ec_rx_entries[], ec_tx_entries[];
extern const size_t ec_rx_count, ec_tx_count;
extern const uint16_t ec_rx_index, ec_tx_index;
#endif
