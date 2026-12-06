# Output watchdog experiment

Start the simulator on a configured IgH TAP with a 10 ms output timeout.

```sh
sudo ./build/ecsim -i ecsim0 -n 7 -w 10
```

Run your cyclic application against the simulator. After reaching OP, a gap in
accepted output writes can trigger the watchdog. To exercise expiry and recovery
reproducibly without relying on host scheduling, run the CTest below.

`-w MS` is an opt-in experimental timeout (0/off by default), not a claim about
the drive firmware default and not an implementation of ESC registers 0x0400 /
0x0420. It monitors successful logical output accesses to enabled SM2 when its
watchdog control bit is set. The first accepted write in SAFEOP or OP arms it.
Subsequent writes refresh it. Expiry changes AL status to SAFEOP+ERROR (0x14),
with code 0x001b, and prints the measured output gap and threshold. AL-control
requests without acknowledgement leave the fault latched. An acknowledgement
of the current state (0x14) or INIT (0x11) clears it. No CiA402 model is added.

Expiry is checked before incoming EtherCAT frames and on 1 ms idle polling.
The diagnostic reflects userspace simulator processing times, which can include
scheduler jitter; packet-capture TX times are a different observation point.
This simplified model does not enforce initial-output deadlines, full-SM-write
coverage, physical process-RAM writes, or device-specific watchdog rearming.

The deterministic test covers SAFEOP and OP expiry,
refresh by output writes, non-refresh by reads/unmapped writes, latched errors,
acknowledgement, disabled SM watchdog, and 31 ms gaps under 10/100 ms thresholds.

```sh
ctest --test-dir build -R watchdog_behavior --output-on-failure
```
