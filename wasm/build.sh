#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")"
./build-worldline.sh
./build-ou-classic.sh
