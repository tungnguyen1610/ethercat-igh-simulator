# Register simulation review (original baseline)

Update: the downstream-disconnection implementation now passes the regression checks
in `tests/register_behavior.c`, also registered with CTest. See README for the current IgH CLI workflow and model limits. The findings below record the pre-implementation
baseline; they are not the current test results.

Scope: register semantics, port state, frame traversal, and reproducible faults.
No mailbox, Sync Manager, PDO mapping, or production behavior changes are included
in this audit. The added tests deliberately fail where behavior is missing.

## Port-closure example

`0x0101` is the second byte of ESC DL Control (`0x0100..0x0103`).
Its two-bit fields select P0, P1, P2, P3 respectively:
00 = auto, 01 = auto-close, 10 = forced open, 11 = forced closed.
Thus writing one byte `0x0C` forces P1 closed and puts the other ports in auto.
To preserve other modes, update only bits 3:2: `(old & ~0x0C) | 0x0C`.

For Master -> S0 -> S1 -> S2, closing S1/P1 should produce:

| Observable on a subsequent frame | Expected |
| --- | --- |
| Read S1 `0x0101` | P1 field = 11 |
| S1 physical neighbor | Still S2 |
| S1 DL Status `0x0110` bit 5 | Link remains up with cable attached |
| S1 DL Status bit 10 | Loop closed |
| FPRD targeting S1 | Responds |
| FPRD targeting S2 | No contribution to WKC |
| BRD of identification | WKC contribution = 2 |
| Restore P1 auto while cable remains attached | S2 reachable again |

Closing a loop is not a cable disconnect: keep physical link, requested mode,
and effective forwarding state separate. The tests deliberately check subsequent
frames; timing of closure within the write frame needs an explicit model.

Reference: [Beckhoff ESC register description, DL Control and DL Status](https://download.beckhoff.com/download/document/io/ethercat-development-products/ethercat_esc_datasheet_sec2_registers_v3.3.pdf).

## Proposed design

1. **Register descriptors in the slave layer.** Define address range, reset value,
   writable masks, and optional read/write callbacks. Start with identification,
   station address, DL Control and DL Status. Keep the byte array for storage;
   synthesize status from device state. Dispatch callbacks for any overlapping
   access, including a one-byte write in the middle of a register. Merge all
   bytes of a transaction before applying side effects. Reserved and read-only
   bits follow the selected ESC profile rather than accepting arbitrary writes.
   Register access should report read/write success separately for WKC handling;
   ignored read-only writes need the profile's actual WKC semantics.
2. **One port-state model.** Store physical connection/link, requested mode and
   effective loop state separately. Derive DL Status and traversal from that
   same state. Auto-close needs a latch/rearm rule, not simply `!link_up`.
   Implement auto and forced closed first, then forced open and auto-close
   with explicit lost-frame and recovery behavior.
3. **Traverse the reachable bus.** For the existing linear graph, walk from S0
   along open downstream links; do not iterate every slave regardless of ports.
   A closed P1 loops frames back while its downstream devices retain their state.
   Advance AP and broadcast position fields for each traversed ESC. Keep physical
   identity separate from position in the current traversal. Define when control
   writes affect routing; a frame-boundary snapshot is a useful initial
   approximation, but document it as such instead of claiming bit-level fidelity.
4. **Command-specific datagram handling.** Preserve incoming write data before
   reading, OR BRD results, and calculate WKC from the command and successful
   operations. Handle APRW/FPRW/BRW explicitly rather than composing two boolean
   predicates over an already modified buffer.
5. **Configurable fault events.** Replace hard-coded slave indices and static
   wall-clock state with context-owned events and an injected simulation clock.
   Suggested event fields: slave, port, start, duration, repeat, action, and
   optional command/register filter. Keep cable loss, power loss, register
   nonresponse, and whole-frame loss as different actions. Use deterministic
   clock advancement in tests and monotonic time in TAP mode. Schedule events
   independently of incoming frames so an idle TAP does not freeze the model.
   Log the event and resulting link/loop/reachability change.

Recommended order: fix datagram semantics and partial writes; add DL Control
side effects and reachable traversal; add fault scheduling and diagnostic
counters. AL transition validation can follow independently, without adding PDO
or mailbox support. Choose an explicit supported ESC profile before expanding
register coverage.

Protocol reference: [Beckhoff EtherCAT commands, addressing and WKC](https://infosys.beckhoff.com/content/1033/tc3_io_intro/1257993099.html).

## Measured baseline

Run from the repository:

```sh
sh tests/run_register_audit.sh
```

The harness constructs EtherCAT frames and calls the real `ec_process_frame()`
with a freshly initialized three-slave chain. No copied implementation, TAP,
master, or root privileges are needed. Exit code 1 means an assertion failed.
It is an opt-in audit, not a passing regression suite or default build target.

| Check | Result |
| --- | --- |
| Fixed-address identification read | PASS |
| AP station assignment followed by FP read | PASS |
| Port control write reads back | PASS |
| P1 closure updates loop status and preserves physical link | FAIL |
| Downstream slave stops responding after closure | FAIL |
| BRD WKC decreases after closure | FAIL |
| Identification register rejects modification | FAIL |
| Partial station-address write updates matching | FAIL |
| FPRW writes incoming bytes and returns previous bytes | FAIL |
| FPRW WKC increment is 3 | FAIL |
| BRD combines values with bitwise OR | FAIL |
| APRD returns incremented position field | FAIL |
| Truncated payload rejected | PASS |

Result: **4 passed, 9 failed**. Failures are independent checks, not necessarily
nine separate defects. The CMake executable build succeeded. The same audit ran
under AddressSanitizer and UndefinedBehaviorSanitizer without reported memory or
undefined-behavior errors; leak detection was disabled because this environment's
ptrace setup prevents LeakSanitizer from running.

Live IgH integration was not run: `/usr/local/bin/ethercat` exists, but
`/dev/EtherCAT*` and `/dev/net/tun` are unavailable here.

## Additional inspection findings

- `esc_write()` accepts writes to all bytes and only has AL/station/alias side
  effects. DL Status is generated during topology initialization only.
- `ec_process_frame()` ignores port routing and the `reachable` field.
- The fault filter and timer select all slaves with position >= 3, although the
  comment and log say S3. They suppress one datagram contribution, not a whole
  Ethernet frame. This is useful synthetic fault injection but should be named
  accordingly.
- Fault timing uses a function-static start time shared across contexts, and
  ticks only after TAP traffic. The phase is relative to startup, not to the
  three-second activation threshold described in the comment.
- README says P0 is closed and fault injection is absent; source initializes P0
  open and implements a fault pattern. Use hardware semantics as the baseline
  and update the documentation when the model is implemented.
- Topology initialization resets only ports 0..2 (`p < 3`); initial slave setup
  masks this because it resets all four, but repeated topology setup can retain
  stale P3 state.

Next acceptance tests after implementation: reopen/recovery, last-slave closure,
all four loop modes, partial and multi-byte DL Control accesses, cable loss on
both endpoints, fault activation/recovery boundaries, and multiple datagrams in
one frame. Keep these distinct from live IgH rescan validation.
