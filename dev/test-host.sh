#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")/.."
mkdir -p build
python3 AIDIAG/Luminol/tools/sdkgen.py
gcc -std=gnu11 -O1 -g -Wall -Wextra -Werror -no-pie -fno-omit-frame-pointer \
    -fsanitize=address,undefined -DS5_HOST_TEST -IAIDIAG/Luminol/sdk/include \
    AIDIAG/Luminol/tests/test_aimic_host.c -o build/hostmic
gcc -std=gnu11 -O1 -g -Wall -Wextra -Werror -no-pie -ffunction-sections -fdata-sections \
    -Wl,--gc-sections -fsanitize=address,undefined -DS5_HOST_TEST \
    -IAIDIAG/Luminol/sdk/include -IAIDIAG/Luminol/sdk/include/generated -IAIDIAG/Luminol/loader -IAIDIAG/Luminol/core \
    AIDIAG/Luminol/tests/test_aimic_q.c AIDIAG/Luminol/sdk/src/s5_key.c -o build/qtest
build/qtest
gcc -std=gnu11 -O1 -g -Wall -Wextra -Werror -no-pie -fno-omit-frame-pointer \
    -fsanitize=address,undefined -DS5_HOST_TEST -IAIDIAG/Luminol/sdk/include \
    AIDIAG/Luminol/tests/test_lumi_playback.c -pthread -o build/playback_test
timeout 10 build/playback_test
export S5_HOSTMIC="$PWD/build/hostmic"
if [[ "${1:-}" == "--build-only" ]]; then
    echo "Built $S5_HOSTMIC"
    exit 0
fi
python3 AIDIAG/Voice/tests/loopback.py
python3 AIDIAG/Voice/tests/loopback.py --ai
python3 AIDIAG/Voice/tests/loopback.py --auto
python3 AIDIAG/Voice/tests/loopback.py --manual
