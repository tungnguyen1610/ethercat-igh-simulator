#ifndef ECSIM_SIMULATION_H
#define ECSIM_SIMULATION_H
#include "model.h"
void slave_init (struct ec_sim_slave *s, uint16_t ring_position, bool verbose);
void slave_set_junction_profile (struct ec_sim_slave *s);
void slave_set_linear_topology (struct ec_sim_context *ctx);
bool slave_set_cu1128_topology (struct ec_sim_context *ctx);
void slave_update_dl_status (struct ec_sim_slave *s);
void slave_tick (struct ec_sim_slave *s);
void ec_watchdog_tick (struct ec_sim_slave *s, uint64_t now);
void ec_watchdog_output (struct ec_sim_slave *s, uint64_t now);
void slave_refresh_bus (struct ec_sim_context *ctx);
/* Cable between slaves[index]/P1 and slaves[index+1]/P0. */
bool slave_set_downstream_link (struct ec_sim_context *ctx, size_t index,
                                bool up);
bool slave_register_read (struct ec_sim_slave *, uint16_t, uint8_t *, size_t);
bool slave_register_write (struct ec_sim_slave *, uint16_t, const uint8_t *,
                           size_t);
int ec_process_frame (struct ec_sim_context *ctx, uint8_t *frame,
                      size_t frame_len);

bool ec_sim_init (struct ec_sim_context *, size_t, bool);
bool ec_sim_load_topology (struct ec_sim_context *, const char *, bool);
bool ec_sim_init_cu1128 (struct ec_sim_context *, bool);
void slave_apply_dl_control (struct ec_sim_slave *);
void slave_apply_al_control (struct ec_sim_slave *);
void sii_build (struct ec_sim_slave *);
uint16_t sii_read_word (const struct ec_sim_slave *, uint16_t);
void sii_write_word (struct ec_sim_slave *, uint16_t, uint16_t);
bool sii_register_read (struct ec_sim_slave *, uint16_t, uint8_t *, size_t);
bool sii_register_write (struct ec_sim_slave *, uint16_t, const uint8_t *,
                         size_t);
void ec_od_init (struct ec_sim_slave *);
struct ec_od_entry *ec_od_find (struct ec_sim_slave *, uint16_t, uint8_t);
uint32_t ec_od_write (struct ec_sim_slave *, struct ec_od_entry *,
                      const uint8_t *, size_t);
size_t ec_coe_request (struct ec_sim_slave *, const uint8_t *, size_t,
                       uint8_t *, size_t);
/* -1: not a mailbox access; 0: denied; 1: handled. */
int ec_mailbox_read (struct ec_sim_slave *, uint16_t, uint8_t *, size_t);
int ec_mailbox_write (struct ec_sim_slave *, uint16_t, const uint8_t *,
                      size_t);
void ec_mailbox_refresh (struct ec_sim_slave *);
uint64_t ec_monotonic_ns (void);
void ec_dc_refresh (struct ec_sim_slave *);
void ec_dc_written (struct ec_sim_slave *, uint16_t, size_t);
unsigned ec_logical_access (struct ec_sim_slave *, uint8_t, uint32_t,
                            uint8_t *, size_t);
#endif
