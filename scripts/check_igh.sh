#!/usr/bin/env bash
set -euo pipefail
printf '%-28s' 'ethercat command: '; command -v ethercat || true
printf '%-28s' 'kernel: '; uname -r
printf '%-28s' 'TAP: '; ip link show ecsim0 2>/dev/null || true
printf '\nIgH master:\n'
sudo ethercat master || true
printf '\nIgH slaves:\n'
sudo ethercat slaves || true
