#!/usr/bin/env bash
# Add a PMF-required station for the emulator's virtual network. Keep both
# the production sources and the production image untouched.
set -euo pipefail
scratch=$(mktemp -d)
trap 'rm -rf -- "$scratch"' EXIT
mkdir -p "$scratch/firmware" "$scratch/scripts" /work/fixture
cp -r --reflink=auto firmware/{master,components} "$scratch/firmware/"
cp scripts/firmware.py "$scratch/scripts/"
cp tests/pmf_station.c "$scratch/firmware/master/main/"
cd "$scratch"
# AP+STA leaves no level-1 interrupt for the USB host on core 0. Keep USB
# initialization on core 1 in this fixture and leave the radio on core 0.
if [[ -f firmware/master/sdkconfig ]]; then
    mv firmware/master/sdkconfig original-sdkconfig
fi
printf '\nCONFIG_ESP_MAIN_TASK_AFFINITY_CPU1=y\n' >> firmware/master/sdkconfig.defaults
cat >> firmware/master/main/CMakeLists.txt <<'CMAKE'

target_sources(${COMPONENT_LIB} PRIVATE pmf_station.c)
target_link_libraries(${COMPONENT_LIB} INTERFACE "-Wl,--wrap=esp_wifi_start,-u,__wrap_esp_wifi_start")
CMAKE
printf '#!/bin/sh\nexec "%s" -j4 "$@"\n' "$(command -v ninja)" > ninja
chmod +x ninja
export PATH="$scratch:$PATH"
python scripts/firmware.py --role master --output /work/fixture
mv build/firmware/master/kvm_master.elf /work/fixture/
