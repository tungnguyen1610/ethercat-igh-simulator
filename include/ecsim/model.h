#ifndef ECSIM_MODEL_H
#define ECSIM_MODEL_H
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "register_map.h"
#include "profile.h"
typedef enum {
    EC_SIM_TOPO_LINEAR = 0,
    EC_SIM_TOPO_TREE,
    EC_SIM_TOPO_CU1128 = EC_SIM_TOPO_TREE
} ec_sim_topology_t;

struct ec_sim_port {
    uint8_t desc;
    bool link_up;
    bool loop_closed;
    bool signal_detected;
    bool auto_close_latched;
    int connected_slave;       /* -1 = no physical neighbor */
};

#define ECSIM_OD_MAX 64
#define ECSIM_OD_BYTES 64
#define ECSIM_MBOX_SIZE 128
struct ec_od_entry {
    uint16_t index, type;
    uint8_t sub, size;
    bool writable;
    const char *name;
    uint8_t data[ECSIM_OD_BYTES];
};
struct ec_mailbox {
    uint8_t response[ECSIM_MBOX_SIZE];
    bool full;
};

struct ec_sim_slave {
    uint32_t vendor, product, revision;
    char device_name[64];
    struct ec_sm_profile sms[4];
    uint16_t map_index[2];
    size_t entry_count[2];
    struct ec_pdo_entry entries[2][8];
    char entry_names[2][8][64];
    struct ec_od_entry od[ECSIM_OD_MAX];
    size_t od_count;
    struct ec_mailbox mailbox;
    uint64_t dc_now, dc_adjust; /* monotonic frame time and clock correction */
    uint32_t dc_rx_delay, dc_return_delay; /* Synthetic traversal delays, ns. */
    uint16_t ring_position;
    uint16_t station_address;
    uint16_t alias_address;
    uint8_t state;
    struct ec_sim_port ports[4];
    bool is_junction;

    uint8_t esc[0x10000];
    uint16_t sii[256];
    uint16_t sii_pending_word;
    bool sii_busy;
    uint8_t sii_cmd;
    bool reachable;
    bool drop_al_status;

    uint64_t watchdog_ns, watchdog_last_output_ns;
    bool watchdog_armed;
    bool verbose;
};

struct ec_sim_topology {
    ec_sim_topology_t type;
    size_t slave_count;
};

struct ec_sim_context {
    struct ec_sim_slave slaves[ECSIM_MAX_SLAVES];
    size_t slave_count;
    struct ec_sim_topology topology;
    bool verbose;
};

#endif
