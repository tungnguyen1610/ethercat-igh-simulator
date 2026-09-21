#!/usr/bin/env bash
set -euo pipefail
IFACE="${1:-ecsim0}"
MAC="02:00:00:ec:ca:70"

if ip link show "$IFACE" >/dev/null 2>&1; then
    echo "$IFACE already exists"
else
    ip tuntap add dev "$IFACE" mode tap
fi
ip link set dev "$IFACE" address "$MAC"
ip link set dev "$IFACE" mtu 1500
ip link set dev "$IFACE" up

echo
ip link show "$IFACE"
echo
echo "IgH generic-driver setting:"
echo "  MASTER0_DEVICE=\"$MAC\""
echo "  DEVICE_MODULES=\"generic\""
