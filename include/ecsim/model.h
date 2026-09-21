#ifndef ECSIM_MODEL_H
#define ECSIM_MODEL_H
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "register_map.h"
typedef enum {
    EC_SIM_TOPO_LINEAR = 0
} ec_sim_topology_t;

struct ec_sim_port {
    uint8_t desc;
    bool link_up;
    bool loop_closed;
    bool signal_detected;
    bool auto_close_latched;
    int connected_slave;       /* -1 = no physical neighbor */
};

struct ec_sim_slave {
    uint16_t ring_position;
    uint16_t station_address;
    uint16_t alias_address;
    uint8_t state;
    struct ec_sim_port ports[4];

    uint8_t esc[0x10000];
    uint16_t sii[256];
    uint16_t sii_pending_word;
    bool sii_busy;
    uint8_t sii_cmd;
    bool reachable;
    bool drop_al_status;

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
