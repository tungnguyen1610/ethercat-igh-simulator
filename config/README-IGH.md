# IgH configuration for the simulator

The TAP setup script creates `ecsim0` with MAC address:

```text
02:00:00:ec:ca:70
```

Configure the IgH generic driver to use that device. Depending on the
installation, the file is commonly `/etc/ethercat.conf` or
`/etc/sysconfig/ethercat`.

Recommended configuration:

```text
MASTER0_DEVICE="02:00:00:ec:ca:70"
DEVICE_MODULES="generic"
```

Do not attach the same IgH master to the physical EtherCAT NIC during this
simulation test.
