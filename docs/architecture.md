# Architecture and extension points

## Data flow

```text
IgH CLI -> IgH master -> TAP -> ec_process_frame()
                                 |
                                 +-> topology route snapshot
                                 +-> addressed slave register access
                                         +-> SII transaction handler
                                         +-> register storage and write hooks
                                                 +-> AL state
                                                 +-> DL port state
```

`ec_sim_context` owns slave state. `ec_sim_init()` initializes it consistently
for applications and tests. The core has no sockets, Linux headers, threads or
TAP dependencies. `ec_process_frame()` mutates the supplied frame into
the reply. TAP only transports bytes.

The existing `include/ecsim.h` remains an umbrella for compatibility. Core
modules include `ecsim/simulation.h`; transport includes `ecsim/transport.h`.

## Registers

`src/esc/registers.c` is the sole generic register entry point. It merges all
writable bytes before invoking each overlapping write hook once. Hook ranges
are half-open, so byte writes and wider writes trigger the same side effects.
Identification and DL Status remain protected. SII transaction handling lives
in `sii.c`; its existing scan compatibility is preserved.

To add a register side effect, define constants in `register_map.h`, implement
its behavior in the owning ESC module, and attach an overlapping range in
`write_hooks`. For a block with generated reads or special access semantics,
add a block handler at the register entry point, following the SII delegation.
Do not introduce feature-specific branches in the TAP event loop.

## drive profile and mailbox extension

The build includes the fixed wire layout in `src/profile/drive_profile.c`. Both SII and the
per-slave object dictionary use that profile; PDO entry order is not duplicated
in hand-written tables. The dictionary owns mutable values and validates writes.

`src/esc/mailbox.c` handles configured SM0/1 windows, status and request/response
ownership. `src/protocol/coe.c` handles CoE payloads and SDO Info. Generic register
access returns success/failure so the frame engine can calculate WKC for rejected
mailbox accesses. See [mailbox-coe.md](mailbox-coe.md) for the supported subset.

The process-data module translates four configurable FMMUs for LRD/LWR/LRW,
including bit offsets, SM2/3 activation and AL-state gating. Rx bytes update the
dictionary in OP; Tx bytes come from the dictionary in SAFEOP and OP. SAFEOP
acknowledges output transfers without applying them. Each slave contributes at
most one read and one write to WKC per logical datagram.

The DC module uses a shared monotonic timestamp per frame, configurable offsets,
and immediate clock correction for system-time writes. ARMW/FRMW read the
selected slave and write the others, following the
[Beckhoff command definitions](https://download.beckhoff.com/download/Document/io/ethercat-development-products/ethercat_esc_datasheet_sec1_technology_v2.5.pdf).
Register 0x0141 advertises an enabled system-time loop and SYNC unit (0x05),
consistent with the DC/64-bit features at 0x0008. Port timestamp capture models
100 ns one-way delay per reachable linear link: port 0 captures forward arrival,
port 1 captures the downstream return, and 0x0918 latches the same local arrival
as port 0. This allows masters to calculate nonzero propagation delays; closed
links shorten the measured route. These are deterministic synthetic timestamps,
not actual frame delays. Runtime clocks still use ideal immediate correction. DC
cycle/activation/start registers retain configuration but do not schedule SYNC
pulses. AL transitions remain permissive apart from latched watchdog errors.
See [watchdog timing and acknowledgement](watchdog-experiment.md).

Future work: CiA 402 drive transitions, motor dynamics,
and hardware-accurate SM buffering/DC timing.

## Port closure through IgH

Closing S2/P1 keeps the local physical link up. Its DL Status changes from
`0x5a30` to `0x5e30`, and downstream slaves stop contributing to the working
counter. IgH may retain error flags for those slaves or rescan the shortened
bus. Restoring automatic loop control makes all seven positions reachable.
`tests/igh_smoke.py` checks closure, downstream access and recovery through
the master CLI.
