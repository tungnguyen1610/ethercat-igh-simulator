# drive CST mailbox/CoE profile

The checked-in profile records the example drive RxPDO 0x1605 and TxPDO
0x1A06 layouts. Each simulated drive defaults to mode 10 (CST) at
0x6060 / 0x6061. Both layouts occupy 16 bytes including padding.

| Rx byte offset | Object | Width | Meaning |
| --- | --- | --- | --- |
| 0 | 607A:00 | 32 | Target position |
| 4 | 60FF:00 | 32 | Target velocity |
| 8 | 6071:00 | 16 | Target torque |
| 10 | 6072:00 | 16 | Max torque |
| 12 | 6040:00 | 16 | Controlword |
| 14 | 6060:00 | 8 | Mode |
| 15 | padding | 8 | Zero index |

| Tx byte offset | Object | Width | Meaning |
| --- | --- | --- | --- |
| 0 | 603F:00 | 16 | Error code |
| 2 | 6041:00 | 16 | Statusword |
| 4 | 6064:00 | 32 | Actual position |
| 8 | 606C:00 | 32 | Actual velocity |
| 12 | 6077:00 | 16 | Actual torque |
| 14 | 6061:00 | 8 | Mode display |
| 15 | padding | 8 | Zero index |

FMMUs, logical process data and idealized DC synchronization support the
OP-focused application test described in [README-IGH](../config/README-IGH.md).
CiA 402 drive state/dynamics remain future work. Statusword starts at switch-on-disabled;
controlword writes currently store data without driving a state machine.

## Mailbox transport

The ESI supplies a 128-byte SM0 output mailbox at 0x1000 and a 128-byte SM1 input
mailbox at 0x1080. IgH configures the SM register pages at 0x0800 and 0x0808.
The transport honors their configured addresses/lengths (34..128 bytes), enable,
PDI-disable, direction/mode, and AL INIT gating. Requests commit when a write
reaches the last byte of the receive mailbox. Responses set SM1 status bit 3;
a fetch reaching the last byte clears it. A pending reply cannot be overwritten.
Rejected/empty mailbox accesses contribute zero WKC. The processing is immediate
and single-request, with no mailbox repeat/retransmission state machine yet.

Only CoE is advertised, even though the source ESI also lists FoE. SII exposes
four SM descriptions and the selected PDO layouts, with no FMMU capability.
EEPROM read-checks return both 16-bit words; identity and category lengths are
therefore transferred without the old high-word truncation.

## Supported CoE subset

- Expedited scalar upload/download; normal uploads fitting a single mailbox
  (including 0x1008 device name); normal single-mailbox downloads of scalar data.
- SDO Info object list, object descriptions and entry descriptions, allowing
  `ethercat sdos` and typed CLI discovery.
- Identity 0x1018, device type/name/error register, 0x1C00 SM types,
  0x1C12/0x1C13 assignments, selected fixed mappings, and their non-padding
  process objects. The full ESI dictionary is not synthesized.
- Unknown index/subindex, read-only writes, size mismatch, unsupported access,
  and invalid CST mode return SDO aborts.
- Only CST is accepted at 0x6060. PDO maps are fixed as specified by the ESI.
  Assignment writes in PREOP use disable (subindex 0 = 0), write the selected
  PDO at subindex 1, then enable (subindex 0 = 1). Other maps are rejected.

Complete Access, segmented transfers, dynamic mapping, FoE, and mailbox repeat
recovery are unsupported. SII does not advertise Complete Access or configurable
mapping. Unsupported requests return errors instead of silently changing data.
Physical feedback values are placeholders, not a torque or motion model.

## Validation

`ctest --test-dir build --output-on-failure` runs the offline suites without
IgH/TAP. Mailbox tests cover all seven slaves, independent values, identity,
CST, map entries/padding, assignments, SDO Info, malformed requests, access
aborts, SM status/consumption, backpressure and downstream port closure.

For live integration with a configured TAP/master and no existing simulator:

```sh
python3 tests/igh_coe_smoke.py
```

It starts and stops its own simulator. The test verifies typed IgH uploads,
downloads, SDO dictionary discovery, identities, selected mappings and aborts.
Use sudo if the host device permissions require it. To test a simulator already
running in another terminal, use `python3 tests/igh_coe_smoke.py --existing`;
this mode restores test torque values and leaves that simulator running.

Mailbox SM0/1
roles follow [Beckhoff's EtherCAT slave documentation](https://infosys.beckhoff.com/content/1033/tcsystemmanager/1092536331.html).
The CoE wire implementation was checked against the local IgH master's
`master/mailbox.c`, `master/fsm_coe.c` and SII parsing in `master/slave.c`.

## PASS/FAIL test cases

Start the simulator in one terminal:

```sh
sudo ./build/ecsim -i ecsim0 -n 7
```

Then run the live suite (use sudo if EtherCAT device access requires it):

```sh
python3 tests/igh_coe_smoke.py --existing
```

The suite reports 42 named cases when setup and identities are valid:

| Cases | Checks |
| --- | --- |
| 1 | Seven healthy PREOP slaves |
| 7 | ESI vendor/product/revision and unique serials |
| 7 | CST command and displayed mode equal 10 |
| 7 | Rx assignment, all seven 0x1605 entries and padding |
| 7 | Tx assignment, all seven 0x1A06 entries and padding |
| 7 | Positive/negative torque SDO round-trip, neighbor isolation, restoration |
| 6 | Device-name upload, SDO Info, read-only/unknown-object/unknown-subindex/mode aborts |

Each case prints `PASS` or `FAIL` with the expected and observed values on
mismatch. The final line reports passed/failed counts. Test writes are gated by
all seven expected simulator identities and modified values are restored. A
failed restoration also fails its test. `--existing` leaves your process running.

Exit codes: **0 = PASS**, **1 = FAIL**, **2 = BLOCKED** (missing simulator/device,
permissions, or discovery timeout). Configure the wait with `--timeout 30`.
An unavailable live setup never counts as a passing CoE test.

Offline validation remains:

```sh
cmake --build build -j
ctest --test-dir build --output-on-failure
```

## Startup error settings

Object `0x10F1` follows the example drive ESI: subindex 0 is a read-only UINT8
count of 2, subindex 1 is writable UINT32 Local Error Reaction (default 1),
and subindex 2 is writable UINT16 Sync Error Counter Limit (default 4).
Two-byte startup downloads to `0x10F1:02` are accepted and readable back,
independently per slave. These settings are stored only; synchronization-error
counting and fault reactions are not simulated.
