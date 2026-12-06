# EtherCAT simulator for IgH

Run an IgH EtherCAT master against virtual slaves on a Linux TAP interface. The default bus is a daisy chain of seven example drives in cyclic synchronous torque (CST) mode.

| Feature | Supported behavior |
| --- | --- |
| Topology | Daisy chains, stars and nested junctions. Simulator XML defines the wiring, and port traversal determines slave positions. |
| Slave states | INIT, PREOP, SAFEOP and OP. The cyclic example checks each drive’s state and the domain working counter. |
| ESC registers | Station addressing, SII reads, port status and loop control. Closing a port isolates its downstream branch. |
| Mailbox and SDO | CoE uploads, downloads, dictionary discovery and SDO aborts through SM0/SM1. |
| Cyclic PDOs | Per-drive RxPDO and TxPDO layouts from ESI profiles, SM2/SM3 and FMMU-mapped logical reads and writes. |
| Distributed clocks | Idealized 64-bit clock, master offset correction and synthetic port receive timestamps. |
| Output watchdog | Optional SM2 timeout (`-w MS`). Expiry latches SAFEOP+ERROR with AL status code `0x001b`. |

## Architecture

```text
IgH application or CLI → IgH master → Linux TAP → ecsim_core
```

The TAP loop passes each Ethernet frame to `ecsim_core`. The core routes datagrams through reachable slaves, applies register, mailbox or PDO accesses, and updates the working counter. The offline tests call the same core directly. See the [architecture notes](docs/architecture.md).

## Build and test

On Linux, install a C11 compiler, CMake 3.20+, Make or Ninja, and the libxml2 development headers (`libxml2-dev` on Ubuntu). The offline tests run without IgH or TAP.

```bash
cmake -S . -B build
cmake --build build --parallel
ctest --test-dir build --output-on-failure
```

## Run with IgH

Configure master 0 to use the `ecsim0` TAP interface with the generic driver. For the pinned IgH sources, run `git submodule update --init third_party/igh`. See the [TAP and IgH setup guide](config/README-IGH.md).

Run the [mixed star](examples/topologies/star.xml) in one terminal:

```bash
sudo ./build/ecsim --topology examples/topologies/star.xml
```

A drive's `count` sets the number of identical drives in a daisy chain. For
example, `<drive port="3" count="4" profile="../profiles/drive.xml"/>` connects
the parent's P3 to the first drive's P0. Each following drive connects to the
previous drive's P1. Omitting `count` creates one drive. Profile paths are
relative to the topology file. Nodes without a profile use built-in defaults.

| Junction | P3 | P1 | P2 |
| --- | --- | --- | --- |
| First | 3 drives | Unused | Second junction |
| Second | 4 drives | 2 drives | Third junction |
| Third | 3 drives | Unused | Unused |

### Application OP test

With the IgH development library installed, run the following in a second terminal:

```bash
ethercat slaves
cmake -S . -B build -DECSIM_BUILD_IGH_OP_SMOKE=ON
cmake --build build --target igh_op_smoke
sudo ./build/igh_op_smoke --topology examples/topologies/star.xml
```

The [cyclic C example](examples/igh/drive_to_op.c) reads the same file, checks
each discovered identity, and configures each drive at its wire position.
The star passes after all 15 slaves stay in OP with a working counter of
36 for 100 consecutive cycles.

Drive profiles support a single ESI device, four Sync Managers, and one selected
PDO per direction with up to eight byte-aligned 8/16/32-bit integer entries each.
For profiles with multiple maps, set `rxpdo` and `txpdo` on the drive node
(e.g. `rxpdo="0x1605" txpdo="0x1a06"`). Drives share the simulator’s CST,
CoE and idealized DC behavior.

### Regenerate the built-in profile

To try a different drive profile on one node, set its `profile` attribute to the
ESI XML path and restart the simulator. The simulator reads that XML at startup.

To update the compiled defaults, run the generator from the repository root,
then rebuild:

```bash
python3 scripts/generate_profile.py \
  examples/profiles/drive.xml \
  src/profile/drive_profile.c \
  examples/profiles/junction.xml
cmake --build build --parallel
```

The generator reads the drive identity, RxPDO `0x1605`, TxPDO `0x1a06`, and
Sync Manager definitions from the first argument. It **overwrites the entire C
file** named by the second argument. The optional third argument supplies the
junction identity. Include it when regenerating the repository's built-in profile.
Normal builds compile the checked-in C file. Regeneration is manual.

[Apache-2.0 license](LICENSE)
