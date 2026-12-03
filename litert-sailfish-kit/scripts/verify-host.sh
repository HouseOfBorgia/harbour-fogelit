#!/bin/bash
# Full host-side verification of the reusable kit. The aarch64 artifact build
# is separate because it needs the Sailfish SDK target; run
# scripts/build-litert-aarch64.sh for that.
set -euo pipefail

KIT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
cd "$KIT"

./scripts/fetch-deps.sh
./scripts/build-host-flatc.sh
./scripts/build-litert-host.sh
./scripts/build-smoke.sh

echo "OK: host-side LiteRT kit verification passed"
