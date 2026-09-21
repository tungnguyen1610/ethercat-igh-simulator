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
wall-clock dependencies. `ec_process_frame()` mutates the supplied frame into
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

## Future additions (not implemented)

- **Sync Managers:** add an ESC module owning channel configuration, buffer
  ownership and register access rules. Extend the model with explicit channel
  state and register dispatch with its block handlers.
- **Mailbox:** add a protocol module for mailbox request/response processing,
  using Sync Manager buffers. Keep mailbox payload parsing out of Ethernet
  frame parsing and out of generic ESC storage.
- **PDO/FMMU:** add mapping state and a logical-address handler, then dispatch
  LRD/LWR/LRW to it from the protocol layer. The current logical commands have
  no targets. Test bit offsets, lengths and WKC before advertising support.
- **Device profiles:** centralize supported register counts and SII categories
  when implementing those features. Do not advertise SM/FMMU/mailbox support
  until the corresponding behavior exists.

Keep fixtures as real datagrams passed to the shared core. Test boundary and
cross-register accesses, state transitions, returned data and WKC together.
The suite currently contains 27 checks. Build with ASan/UBSan through ordinary
CMake compiler/linker flags when checking memory behavior.

## Validation of this refactor

The host IgH master discovered all seven simulated slaves. Closing S2/P1 through
`ethercat reg_write -p 2 -t uint8 0x0101 0x0c` produced S3..S6 `PREOP E`.
S2 status read `0x5e30`, and an S3 identification read failed with I/O error.
Restoring `0x00` returned S2 status to `0x5a30`, all slaves to `PREOP +`, and
S3 identification reads to `0x01`.

The historical pre-implementation audit is retained in
[register-simulation-review.md](register-simulation-review.md); it is not the
current architecture or current test report.
