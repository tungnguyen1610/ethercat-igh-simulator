#!/usr/bin/env python3
"""Opt-in live test. Requires a configured TAP, IgH, and no running simulator.
Starts a seven-slave simulator, tests port closure/recovery, then stops it.
"""
import pathlib
import subprocess
import time

ROOT = pathlib.Path(__file__).resolve().parents[1]


def cli(*args, check=True):
    return subprocess.run(["ethercat", *args], capture_output=True, text=True,
                          timeout=10, check=check)


def wait_for(predicate, description):
    deadline = time.monotonic() + 60
    while time.monotonic() < deadline:
        if predicate():
            return
        time.sleep(0.2)
    raise RuntimeError(f"Timed out waiting for {description}. Observed:\n{cli('slaves').stdout}")


def states(*expected_flags):
    rows = [line.split() for line in cli("slaves").stdout.splitlines() if line.strip()]
    if any(len(row) < 4 or row[0] != str(i) for i, row in enumerate(rows)):
        return False
    return ([row[3] for row in rows] in expected_flags
            and all(row[2] == "PREOP" for row in rows if row[3] == "+"))


def read(position, address, kind="uint8"):
    return int(cli("reg_read", "-p", str(position), "-t", kind, address).stdout.split()[0], 0)


def write(value):
    cli("reg_write", "-p", "2", "-t", "uint8", "0x0101", hex(value))


if __name__ == "__main__":
    # Only terminate the process created here; never touch an existing service.
    sim = subprocess.Popen([str(ROOT / "build/ecsim"), "-i", "ecsim0", "-n", "7"],
                           stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    original = None
    try:
        def ready():
            if sim.poll() is not None:
                raise RuntimeError("Simulator could not start; check TAP permissions/ownership")
            return states(["+"] * 7)
        wait_for(ready, "seven healthy slaves")
        original = read(2, "0x0101")
        write((original & ~0x0c) | 0x0c)
        # Masters may retain unreachable entries or rescan the shortened bus.
        wait_for(lambda: states(["+"] * 3, ["+"] * 3 + ["E"] * 4), "downstream closure")
        assert read(2, "0x0110", "uint16") & 0x420 == 0x420
        result = cli("reg_read", "-p", "3", "-t", "uint8", "0x0000", check=False)
        assert result.returncode != 0, "downstream slave unexpectedly responded"
        write(original)
        wait_for(lambda: states(["+"] * 7), "recovery")
        assert read(3, "0x0000") == 1
        print("PASS: seven slaves, S2/P1 closure, downstream isolation, and recovery")
    finally:
        try:
            if original is not None and sim.poll() is None:
                write(original)
        finally:
            sim.terminate()
            try:
                sim.wait(timeout=3)
            except subprocess.TimeoutExpired:
                sim.kill()
                sim.wait()
