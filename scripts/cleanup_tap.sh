#!/usr/bin/env bash
set -euo pipefail
IFACE="${1:-ecsim0}"
if ip link show "$IFACE" >/dev/null 2>&1; then
    ip link del "$IFACE"
    echo "removed $IFACE"
else
    echo "$IFACE does not exist"
fi
