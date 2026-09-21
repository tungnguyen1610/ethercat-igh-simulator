# EtherCAT simulator for IgH

A TAP-based virtual EtherCAT bus with 1–32 slaves in a linear chain. Use the
normal IgH CLI to discover slaves, read registers, and close/reopen ports.
Mailbox, Sync Managers, PDO/FMMU mapping and distributed clocks are not yet
implemented. Normal operation has no automatic fault schedule.

## Build and run

```bash
cmake -S . -B build -DCMAKE_BUILD_TYPE=RelWithDebInfo
cmake --build build -j
ctest --test-dir build --output-on-failure
```

Configure TAP and IgH once as described in [config/README-IGH.md](config/README-IGH.md).
Then start the simulator:

```bash
sudo ./build/ecsim -i ecsim0 -n 7
```

Add `-v` for datagram logging. If your user owns the TAP and it is already up,
you can run without sudo. Stop with Ctrl+C. There are no PID-based fault controls.

## Test through IgH

Positions are zero-based: S2 is the third slave.

```bash
ethercat slaves
ethercat reg_read -p 2 -t uint8 0x0101
ethercat reg_read -p 2 -t uint16 0x0110

# Force S2/P1 closed; S3..S6 become unreachable.
ethercat reg_write -p 2 -t uint8 0x0101 0x0c
ethercat slaves

# Restore automatic loop control.
ethercat reg_write -p 2 -t uint8 0x0101 0x00
ethercat slaves
```

Use sudo for these commands if your EtherCAT device permissions require it.
IgH updates its displayed errors asynchronously, so allow its polling cycle to
complete. In the live seven-slave test, closing S2/P1 changed S3..S6 from
`PREOP +` to `PREOP E`; reopening restored `PREOP +`.

`0x0101` contains two-bit loop modes for P0, P1, P2, P3: auto (00), auto-close
(01), forced open (10), forced closed (11). The commands above overwrite the
whole byte. Preserve other port fields when they use non-default settings.

Forced closure keeps the physical link up but closes the forwarding loop:
S2 DL Status changed from `0x5a30` to `0x5e30` in the live test. Downstream
slaves retain internal state but do not contribute to WKC. IgH generates its
communication error display from the missing responses.

## Source layout

| Path | Responsibility |
| --- | --- |
| `src/main.c` | CLI, startup, TAP event loop |
| `src/transport/tap.c` | Linux TAP access |
| `src/protocol/ethercat.c` | Frames, datagrams, AP/FP/broadcast addressing, WKC |
| `src/core/slave.c` | Context/slave initialization |
| `src/core/topology.c` | Physical ports, DL loop control/status, reachability |
| `src/esc/registers.c` | Register storage/access and write-hook dispatch |
| `src/esc/al.c` | Existing minimal AL transitions |
| `src/esc/sii.c` | SII image and EEPROM register transactions |
| `include/ecsim/` | Model, register constants, simulation/transport APIs, byte helpers |
| `tests/register_behavior.c` | In-memory frame regression suite |

`ecsim_core` is a transport-independent CMake library shared by the executable
and tests. [Architecture notes](docs/architecture.md) explain extension points
for future mailbox, Sync Manager and PDO work.

## Automated live test

With TAP/IgH already configured and no simulator running:

```bash
python3 tests/igh_smoke.py
```

The test starts the built simulator, checks discovery, closes/reopens S2/P1 via
IgH, verifies downstream errors and recovery, then stops its own simulator.
It is opt-in and is not part of CTest. It needs permission to access TAP and
write EtherCAT registers. The normal 27-check suite requires neither service.

## Current limits

One master attachment and a linear chain; no junctions or redundant return
cable. Routing is snapshotted at frame entry; a write affects the next frame.
Auto-close supports link-loss latching and write rearm, but not rearm from a
valid frame arriving at a closed external port. Forced-open routing into a
missing cable does not model full frame loss. Temporary DL Control timing is
not implemented. SII and AL behavior retain the existing simplified model.
Unmodeled register bytes still use backing storage; this is not a complete ESC.

The physical-link API remains available for unit tests and future scenarios;
normal interactive testing uses IgH registers only.
