#!/usr/bin/env python3
"""Validate the seven-slave drive CST profile through the actual IgH CLI.
Exit codes: 0 = PASS, 1 = test/cleanup failure, 2 = setup unavailable.
"""
import argparse
import pathlib
import subprocess
import tempfile
import time

ROOT = pathlib.Path(__file__).resolve().parents[1]
RX_MAP = [0x607A0020, 0x60FF0020, 0x60710010, 0x60720010,
          0x60400010, 0x60600008, 0x00000008]
TX_MAP = [0x603F0010, 0x60410010, 0x60640020, 0x606C0020,
          0x60770010, 0x60610008, 0x00000008]


def cli(*args, check=True):
    result = subprocess.run(["ethercat", *map(str, args)], capture_output=True,
                            text=True, timeout=10)
    if check and result.returncode:
        raise RuntimeError(f"ethercat {' '.join(map(str, args))}: "
                           f"{result.stderr.strip() or result.stdout.strip()}")
    return result


def equal(actual, expected, label):
    if actual != expected:
        raise RuntimeError(f"{label}: expected {expected!r}, got {actual!r}")


def upload(position, index, sub=0, kind="uint32"):
    output = cli("upload", "-p", position, "-t", kind, hex(index), sub).stdout
    try:
        return int(output.split()[0], 0)
    except (ValueError, IndexError) as error:
        raise RuntimeError(f"Cannot parse S{position} {index:04x}:{sub:02x}: {output!r}") from error


def download(position, index, sub, value, kind, check=True):
    return cli("download", "-p", position, "-t", kind, "--",
               hex(index), sub, value, check=check)


def wait_ready(sim, timeout):
    deadline = time.monotonic() + timeout
    last = "no slaves"
    while True:
        if sim is not None and sim.poll() is not None:
            raise RuntimeError("Simulator exited; check TAP permissions and setup")
        result = cli("slaves")
        rows = [line.split() for line in result.stdout.splitlines() if line.strip()]
        if len(rows) == 7 and all(len(row) >= 4 and row[0] == str(i)
                                 and row[2] == "PREOP" and row[3] == "+"
                                 for i, row in enumerate(rows)):
            return
        last = result.stdout.strip() or "no slaves"
        if time.monotonic() >= deadline:
            raise RuntimeError(f"Expected seven healthy PREOP slaves; observed: {last}")
        time.sleep(0.2)


class Suite:
    def __init__(self):
        self.passed = 0
        self.failed = 0

    def case(self, name, test):
        try:
            test()
        except (RuntimeError, OSError, subprocess.SubprocessError) as error:
            self.failed += 1
            print(f"FAIL {name}: {error}", flush=True)
            return False
        self.passed += 1
        print(f"PASS {name}", flush=True)
        return True


def identity(pos):
    for sub, expected in [(1, 0x5A65726F), (2, 0x00029252), (3, 1),
                          (4, 0x53494D01 + pos)]:
        equal(upload(pos, 0x1018, sub), expected, f"identity subindex {sub}")


def cst(pos):
    equal(upload(pos, 0x6060, kind="uint8"), 10, "mode command")
    equal(upload(pos, 0x6061, kind="uint8"), 10, "mode display")


def mapping(pos, assignment, index, expected):
    equal(upload(pos, assignment, 0, "uint8"), 1, "assignment count")
    equal(upload(pos, assignment, 1, "uint16"), index, "assigned PDO")
    equal(upload(pos, index, 0, "uint8"), len(expected), "mapping count")
    for sub, value in enumerate(expected, 1):
        equal(upload(pos, index, sub), value, f"{index:04x}:{sub:02x}")
    equal(sum(value & 0xff for value in expected), 128, "total PDO bits")


def torque_roundtrip(pos):
    original = upload(pos, 0x6071, kind="uint16")
    neighbor = (pos + 1) % 7
    untouched = upload(neighbor, 0x6071, kind="uint16")
    try:
        for value in (100 + pos, -100 - pos):
            download(pos, 0x6071, 0, value, "int16")
            equal(upload(pos, 0x6071, kind="uint16"), value & 0xffff, "torque readback")
            equal(upload(neighbor, 0x6071, kind="uint16"), untouched, "other slave unchanged")
    finally:
        download(pos, 0x6071, 0, original, "uint16")
        equal(upload(pos, 0x6071, kind="uint16"), original, "restored torque")


def abort_result(result, code):
    if result.returncode == 0 or code.lower() not in result.stderr.lower():
        raise RuntimeError(f"Expected abort 0x{code}; exit={result.returncode}, "
                           f"stderr={result.stderr.strip()!r}")


def readonly_abort():
    # Writing the existing value is harmless even if access protection is broken.
    value = upload(0, 0x1018, 1)
    abort_result(download(0, 0x1018, 1, value, "uint32", check=False), "06010002")
    equal(upload(0, 0x1018, 1), value, "read-only identity unchanged")


def mode_abort():
    original = upload(0, 0x6060, kind="uint8")
    try:
        abort_result(download(0, 0x6060, 0, 8, "uint8", check=False), "06090030")
        equal(upload(0, 0x6060, kind="uint8"), original, "mode unchanged")
    finally:
        download(0, 0x6060, 0, original, "uint8")


def string_upload():
    output = cli("upload", "-p", 0, "-t", "string", "0x1008", 0).stdout
    if "Example CST drive simulator" not in output:
        raise RuntimeError(f"Unexpected device name: {output!r}")


def dictionary(timeout):
    deadline = time.monotonic() + timeout
    while True:
        output = cli("sdos", "-p", 0).stdout.lower()
        if all(index in output for index in ("0x1605", "0x1a06", "0x6071", "0x6060")):
            return
        if time.monotonic() >= deadline:
            raise RuntimeError("SDO Info dictionary is missing selected PDO/drive objects")
        time.sleep(0.2)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--existing", action="store_true", help="use a running simulator and leave it running")
    parser.add_argument("--timeout", type=float, default=15, help="discovery/dictionary timeout in seconds")
    args = parser.parse_args()
    if args.timeout <= 0:
        parser.error("--timeout must be positive")
    suite = Suite()
    sim = None
    with tempfile.TemporaryFile(mode="w+") as log:
        try:
            if not args.existing:
                sim = subprocess.Popen([str(ROOT / "build/ecsim"), "-i", "ecsim0", "-n", "7"],
                                       stdout=log, stderr=log)
            try:
                wait_ready(sim, args.timeout)
            except (RuntimeError, OSError, subprocess.SubprocessError) as error:
                print(f"BLOCKED discovery: {error}")
                log.seek(0)
                print(log.read().strip())
                print("RESULT: BLOCKED (exit 2); no CoE test passed or failed")
                return 2
            suite.case("seven healthy PREOP slaves", lambda: None)
            # Validate every simulated identity before performing any SDO writes.
            identities = [suite.case(f"S{pos} ESI identity/serial", lambda p=pos: identity(p))
                          for pos in range(7)]
            if not all(identities):
                print("Skipping write tests: expected simulator identities were not verified")
            else:
                for pos in range(7):
                    suite.case(f"S{pos} CST command/display", lambda p=pos: cst(p))
                    suite.case(f"S{pos} RxPDO 0x1605 all entries", lambda p=pos: mapping(p, 0x1c12, 0x1605, RX_MAP))
                    suite.case(f"S{pos} TxPDO 0x1A06 all entries", lambda p=pos: mapping(p, 0x1c13, 0x1a06, TX_MAP))
                    suite.case(f"S{pos} signed torque / isolation / restoration", lambda p=pos: torque_roundtrip(p))
                suite.case("normal device-name upload", string_upload)
                suite.case("SDO Info dictionary", lambda: dictionary(args.timeout))
                suite.case("read-only write abort 0x06010002", readonly_abort)
                suite.case("unknown object abort 0x06020000", lambda: abort_result(
                    cli("upload", "-p", 0, "-t", "uint32", "0x9999", 0, check=False), "06020000"))
                suite.case("unknown subindex abort 0x06090011", lambda: abort_result(
                    cli("upload", "-p", 0, "-t", "uint32", "0x1018", 9, check=False), "06090011"))
                suite.case("unsupported mode abort / restoration", mode_abort)
            result = "FAIL" if suite.failed else "PASS"
            print(f"RESULT: {result} — {suite.passed} passed, {suite.failed} failed")
            return 1 if suite.failed else 0
        except (OSError, subprocess.SubprocessError) as error:
            print(f"RESULT: BLOCKED (exit 2): {error}")
            return 2
        finally:
            if sim is not None:
                sim.terminate()
                try:
                    sim.wait(timeout=3)
                except subprocess.TimeoutExpired:
                    sim.kill()
                    sim.wait()


if __name__ == "__main__":
    raise SystemExit(main())
