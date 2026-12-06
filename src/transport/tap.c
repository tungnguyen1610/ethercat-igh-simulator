#define _GNU_SOURCE
#include "ecsim/transport.h"
#include <errno.h>
#include <fcntl.h>
#include <linux/if_tun.h>
#include <net/if.h>
#include <stdio.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/socket.h>
#include <unistd.h>
#include <stdlib.h>

static int
tun_fd (const char *name, int flags)
{
  struct ifreq ifr;
  int fd = open ("/dev/net/tun", flags);
  if (fd < 0)
    return -errno;
  memset (&ifr, 0, sizeof (ifr));
  ifr.ifr_flags = IFF_TAP | IFF_NO_PI;
  snprintf (ifr.ifr_name, IFNAMSIZ, "%s", name);
  if (ioctl (fd, TUNSETIFF, &ifr) < 0)
    {
      int e = errno;
      close (fd);
      return -e;
    }
  return fd;
}

int
tap_open (const char *name, int *fd)
{
  int f = tun_fd (name, O_RDWR);
  if (f < 0)
    return f;
  *fd = f;
  return 0;
}

int
tap_set_up (const char *name)
{
  int s = socket (AF_INET, SOCK_DGRAM, 0);
  if (s < 0)
    return -errno;
  struct ifreq ifr;
  memset (&ifr, 0, sizeof (ifr));
  snprintf (ifr.ifr_name, IFNAMSIZ, "%s", name);
  if (ioctl (s, SIOCGIFFLAGS, &ifr) < 0)
    {
      int e = errno;
      close (s);
      return -e;
    }
  /* An already configured TAP needs no privileged flag update. */
  if (ifr.ifr_flags & IFF_UP)
    {
      close (s);
      return 0;
    }
  ifr.ifr_flags |= IFF_UP;
  if (ioctl (s, SIOCSIFFLAGS, &ifr) < 0)
    {
      int e = errno;
      close (s);
      return -e;
    }
  close (s);
  return 0;
}

int
tap_delete (const char *name)
{
  int s = socket (AF_INET, SOCK_DGRAM, 0);
  if (s < 0)
    return -errno;
  struct ifreq ifr;
  memset (&ifr, 0, sizeof (ifr));
  snprintf (ifr.ifr_name, IFNAMSIZ, "%s", name);
  int rc = ioctl (s, SIOCGIFFLAGS, &ifr);
  if (rc == 0)
    rc = ioctl (s, SIOCSIFFLAGS, &ifr);
  close (s);
  return rc == 0 ? 0 : -errno;
}

int
tap_read (int fd, uint8_t *buf, size_t cap)
{
  ssize_t n = read (fd, buf, cap);
  if (n < 0)
    return -errno;
  return (int)n;
}

int
tap_write (int fd, const uint8_t *buf, size_t len)
{
  ssize_t n = write (fd, buf, len);
  if (n < 0)
    return -errno;
  return (int)n;
}
