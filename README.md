# EtherCAT simulator for IgH

Run a real IgH EtherCAT master against simulated slaves on a Linux TAP interface.
The default bus has seven example drives in cyclic synchronous torque (CST)
mode. The cyclic test configures PDOs and distributed clocks, requests EtherCAT
OP, and checks the working counter for 100 consecutive cycles. Drive feedback
is static. Motor dynamics and the CiA 402 enable sequence are outside the model.

## Build and test

On Linux, install libxml2 development headers (`libxml2-dev` on Ubuntu), a C11 compiler, CMake 3.20 or newer, and Make or Ninja.
The five offline suites run as an ordinary user without a master, TAP, ESI
download, or physical network adapter.

```bash
cmake -S . -B build -DCMAKE_BUILD_TYPE=RelWithDebInfo
cmake --build build -j
ctest --test-dir build --output-on-failure
```

| CTest suite | What it exercises |
| --- | --- |
| `topology_file` | Load XML examples, verify wire order and isolate a star branch |
| `register_behavior` | Register access, working counters, port closure and recovery, linear and junction routing |
| `mailbox_behavior` | Sync Manager mailboxes, CoE SDO reads/writes, dictionary discovery, access errors |
| `pdo_dc_behavior` | FMMU mapping, logical process data, AL-state gating and distributed-clock registers |
| `watchdog_behavior` | Output refresh, timeout, latched SAFEOP+ERROR and acknowledgement |

GitHub Actions runs these suites with GCC and Clang on pushes and pull requests.
A second job builds IgH, binds the generic driver to a TAP on a disposable runner,
and exercises register access, CoE and the cyclic OP application. With seven
slaves the expected domain working counter is 21. See the [CI workflow](.github/workflows/ci.yml).

## Run with IgH

Configure TAP and IgH once as described in [config/README-IGH.md](config/README-IGH.md).
Then start the simulator:

```bash
sudo ./build/ecsim -i ecsim0 -n 7
```

### Daisy-chain and star topologies

```bash
sudo ./build/ecsim --topology examples/topologies/daisy-chain.xml
sudo ./build/ecsim --topology examples/topologies/star.xml
```

Edit the XML to change the wiring. The single outer drive or junction connects
to the master on P0. Each nested element connects its P0 to the numbered
`port` of its parent. Drives have one outgoing port (1). Junctions have three
(3, 1, 2 in traversal order). Each port accepts one child, including another
junction. Wire traversal determines the zero-based IgH positions. The file
selects the whole bus, so omit `-n`. The original three-ESC preset remains
available through `--junction three-esc`.

This simulator XML describes physical wiring only. Standard master ENI files
require conversion to this format. PDO layout and SDO defaults come from
the drive profile, and the IgH application configures cyclic operation.

Add `-v` for datagram logging. If your user owns the TAP and it is already up,
you can run without sudo. Stop with Ctrl+C. There are no PID-based fault controls.

## Application OP test

The [cyclic C example](examples/igh/drive_to_op.c) takes a daisy chain of
simulated drives to EtherCAT OP. To fetch the same EtherLab IgH 1.6.13 sources
used by CI, run `git submodule update --init third_party/igh`. The offline
simulator build also works without fetching the submodule.

With the IgH library installed, master 0 attached to the simulator TAP, and
one simulated drive running (`sudo ./build/ecsim -n 1`), run:

```bash
cmake -S . -B build -DECSIM_BUILD_IGH_OP_SMOKE=ON
cmake --build build --target igh_op_smoke
sudo ./build/igh_op_smoke 1
```

The example configures PDOs, a startup SDO and distributed clocks. It releases
the master after 100 consecutive cycles in OP with a complete working counter
(3 for one drive), or reports failure after 30 seconds.


See [config/README-IGH.md](config/README-IGH.md#application-op-test) for the
example drive PDO layout, DC configuration, and opt-in IgH OP smoke application.
EtherCAT OP is distinct from the CiA 402 operation-enabled drive state.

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
IgH polls asynchronously. After closure it may rescan and list three slaves,
or retain S3..S6 with an error flag. Reopening restores all seven.

`0x0101` contains two-bit loop modes for P0, P1, P2, P3: auto (00), auto-close
(01), forced open (10), forced closed (11). The commands above overwrite the
whole byte. Preserve other port fields when they use non-default settings.

Forced closure keeps the physical link up but closes the forwarding loop:
S2 DL Status changed from `0x5a30` to `0x5e30` in the live test. Downstream
slaves retain internal state but do not contribute to WKC. IgH generates its
communication error display from the missing responses.

## drive mailbox and CoE

The build uses the [drive wire profile](src/profile/drive_profile.c). All seven slaves use vendor `0x5a65726f`, product `0x00029252`, revision
`1`, and unique simulator serial numbers. The identity matches the top-level ESI device declaration.
The example XML files contain the ESI fields consumed by the generator. Regenerate the table with:

```bash
python3 scripts/generate_profile.py examples/profiles/drive.xml src/profile/drive_profile.c examples/profiles/junction.xml
```

Local vendor XML files under `esi/` are excluded from Git.

```bash
ethercat slaves
ethercat upload -p 0 -t int8 0x6060 0       # CST = 10
ethercat upload -p 0 -t uint32 0x1018 1    # vendor ID
ethercat upload -p 0 -t uint16 0x1c12 1    # RxPDO 0x1605
ethercat upload -p 0 -t uint16 0x1c13 1    # TxPDO 0x1a06
ethercat upload -p 0 -t uint32 0x1605 1    # mapping 0x607a0020
ethercat download -p 0 -t int16 0x6071 0 100
ethercat upload -p 0 -t int16 0x6071 0
ethercat sdos -p 0
ethercat pdos -p 0
```

Target torque writes update the slave's dictionary; they do not simulate motion.
Repeat with `-p 1` through `-p 6` for other slaves. See
[mailbox/CoE details](docs/mailbox-coe.md) for offsets, limits, and tests.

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
| `src/esc/mailbox.c` | Mailbox SM buffers, readiness and transport |
| `src/protocol/coe.c` | SDO upload/download, aborts and SDO Info |
| `src/profile/object_dictionary.c` | Per-slave drive objects and access policy |
| `scripts/generate_profile.py` | ESI-to-C identity, SM and PDO layout generation |
| `include/ecsim/` | Model, register constants, simulation/transport APIs, byte helpers |
| `tests/register_behavior.c` | In-memory frame regression suite |

`ecsim_core` is a transport-independent CMake library shared by the executable
and tests. [Architecture notes](docs/architecture.md) explain extension points
for registers, mailboxes and process data.

## Automated live test

With TAP/IgH already configured and no simulator running:

```bash
python3 tests/igh_smoke.py
```

The test starts the built simulator, checks discovery, closes/reopens S2/P1 via
IgH, verifies downstream isolation and recovery, then stops its own simulator.
It is opt-in and is not part of CTest. It needs permission to access TAP and
write EtherCAT registers. The offline suites run independently.
For CoE integration, run `python3 tests/igh_coe_smoke.py` under the same prerequisites,
or add `--existing` to test a simulator you have already started.

## Current limits

One master attachment, with daisy-chain or branched wiring;
no redundant return cable. Routing is snapshotted at frame entry; a write affects the next frame.
Auto-close supports link-loss latching and write rearm, but not rearm from a
valid frame arriving at a closed external port. Forced-open routing into a
missing cable does not model full frame loss. Temporary DL Control timing is
not implemented. AL behavior retains the existing simplified model.
Unmodeled register bytes still use backing storage; this is not a complete ESC.

The physical-link API remains available for unit tests and future scenarios;
normal interactive testing uses IgH registers only.

## Output watchdog

Use `-w 10` to set a 10 ms output timeout. The default is off. An accepted
logical write to enabled, watchdog-monitored SM2 arms or refreshes the timer.
Expiry latches SAFEOP+ERROR with AL status code `0x001b`. The CLI supplies the
timeout independently of ESC divider/time registers. See the
[watchdog experiment](docs/watchdog-experiment.md) for recovery and timing limits.

## License

The simulator is licensed under [Apache-2.0](LICENSE).
