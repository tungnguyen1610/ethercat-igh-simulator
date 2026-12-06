#ifndef ECSIM_TRANSPORT_H
#define ECSIM_TRANSPORT_H
#include <stddef.h>
#include <stdint.h>
int tap_open (const char *name, int *fd);
int tap_set_up (const char *name);
int tap_delete (const char *name);
int tap_read (int fd, uint8_t *buf, size_t cap);
int tap_write (int fd, const uint8_t *buf, size_t len);

#endif
