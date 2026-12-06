# IgH configuration for the simulator

Run `sudo ./scripts/setup_tap.sh` before starting the master. The script creates `ecsim0` with MAC address:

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

## Application OP test

The simulator supports the example drive vendor/product `0x5a65726f / 0x00029252` and
these fixed PDOs, for cyclic synchronous torque mode:

| PDO | Entries in wire order | Bytes |
| --- | --- | --- |
| Rx `0x1605` | `607a:00/32`, `60ff:00/32`, `6071:00/16`, `6072:00/16`, `6040:00/16`, `6060:00/8`, padding/8 | 16 |
| Tx `0x1a06` | `603f:00/16`, `6041:00/16`, `6064:00/32`, `606c:00/32`, `6077:00/16`, `6061:00/8`, padding/8 | 16 |

Use SM2 output and SM3 input with one PDO each. Four FMMUs and a 64-bit DC
clock are advertised. A representative DC configuration is:

```c
ecrt_slave_config_dc(sc, 0x0300, 1000000, 0, 0, 0);
```

Continue calling application-time, receive/process, queue/send and DC sync
functions in your application loop. DC cycle/start/activation writes are
accepted; the software clock advances with monotonic host time and honors
master offsets and corrections. This is an ideal DC model with zero drift and synthetic port receive timestamps, not a test of real-time jitter or physical SYNC0/SYNC1 pulses.

For a standalone OP check, build the optional IgH application:

```bash
cmake -S . -B build -DECSIM_BUILD_IGH_OP_SMOKE=ON
cmake --build build -j
ctest --test-dir build --output-on-failure
sudo ./scripts/setup_tap.sh
sudo ./build/ecsim -i ecsim0 -n 7
```

Leave the simulator running. In another terminal, with the IgH modules installed
for the running kernel and `/etc/ethercat.conf` set as above:

```bash
sudo systemctl restart ethercat
ethercat slaves
sudo ./build/igh_op_smoke 7
```

The smoke application claims master 0, checks simulator identities, configures
these PDOs with DC at 1 ms, and waits up to 30 seconds for every slave to report
OP and the domain to report complete WKC (`3 * slave_count`) for 100 consecutive
cycles. It releases the master afterward, so OP need not persist after it exits.
Run either this test or your application, not both simultaneously. The smoke
application is opt-in and is not run by CTest.

For your application, configure the requested number of example drive slaves at alias 0,
positions `0..N-1`, and run the simulator with `-n N` (for example `-n 12`).

EtherCAT OP does **not** mean CiA 402 operation enabled. The simulator retains
statusword `0x0040` and static actual-value feedback; it does not execute the
controlword enable sequence or motor dynamics. Rx PDO values are stored in OP,
while SAFEOP acknowledges output transfers without applying them. AL transitions
remain permissive, and the optional SM2 output watchdog takes its timeout
from the simulator CLI. See [watchdog behavior](../docs/watchdog-experiment.md).
