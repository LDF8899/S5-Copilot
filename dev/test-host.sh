#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")/.."
mkdir -p build
python3 AIDIAG/Luminol/tools/sdkgen.py
gcc -std=gnu11 -O1 -g -Wall -Wextra -Werror -no-pie -fno-omit-frame-pointer \
    -fsanitize=address,undefined -DS5_HOST_TEST -IAIDIAG/Luminol/sdk/include \
    AIDIAG/Luminol/tests/test_aimic_host.c -o build/hostmic
export S5_HOSTMIC="$PWD/build/hostmic"
if [[ "${1:-}" == "--build-only" ]]; then
    echo "Built $S5_HOSTMIC"
    exit 0
fi
python3 AIDIAG/Voice/tests/loopback.py
python3 AIDIAG/Voice/tests/loopback.py --ai
