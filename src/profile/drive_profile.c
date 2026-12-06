/* Generated from example drive ESI: Rx 0x1605, Tx 0x1a06. */
#include "ecsim/profile.h"
const uint32_t ec_vendor = 0x5a65726fu;
const uint32_t ec_product = 0x00029252u;
const uint32_t ec_revision = 0x00000001u;
const uint16_t ec_rx_index = 0x1605;
const size_t ec_rx_count = 7;
const struct ec_pdo_entry ec_rx_entries[] = {
    {0x607a, 0, 32, 4, "Target Position"},
    {0x60ff, 0, 32, 4, "Target Velocity"},
    {0x6071, 0, 16, 3, "Target Torque"},
    {0x6072, 0, 16, 6, "Max. Torque"},
    {0x6040, 0, 16, 6, "Control word"},
    {0x6060, 0, 8, 2, "Mode of operation"},
    {0x0000, 0, 8, 5, "Padding"},
};
const uint16_t ec_tx_index = 0x1a06;
const size_t ec_tx_count = 7;
const struct ec_pdo_entry ec_tx_entries[] = {
    {0x603f, 0, 16, 6, "Error code"},
    {0x6041, 0, 16, 6, "Statusword"},
    {0x6064, 0, 32, 4, "Position actual value"},
    {0x606c, 0, 32, 4, "Velocity actual value"},
    {0x6077, 0, 16, 3, "Torque actual value"},
    {0x6061, 0, 8, 2, "Modes of operation display"},
    {0x0000, 0, 8, 5, "Dummy byte"},
};
const struct ec_sm_profile ec_sms[4] = {
    {0x1000, 128, 0x26},
    {0x1080, 128, 0x22},
    {0x1100, 16, 0x64},
    {0x1400, 16, 0x20},
};
const uint32_t ec_junction_vendor = 0x00000002u;
const uint32_t ec_junction_product = 0x04685432u;
const uint32_t ec_junction_revision = 0x00020000u;
