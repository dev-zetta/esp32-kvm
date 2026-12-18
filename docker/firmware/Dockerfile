FROM espressif/idf:v5.5.2@sha256:05cbfc42ed2e987b8026722c15bf1d8523d3e4fd1b4ac04d2e4056f5e0918b99 AS build
WORKDIR /work
ENV IDF_CCACHE_ENABLE=1 CCACHE_DIR=/cache/ccache CCACHE_MAXSIZE=500M \
    IDF_COMPONENT_CACHE_PATH=/cache/components IDF_COMPONENT_CHECK_NEW_VERSION=0 \
    ESP_EMU_DISABLE_AUTOUPDATES=1
COPY firmware/ firmware/
COPY scripts/firmware.py scripts/
COPY docker/firmware/build.sh /usr/local/bin/build-kvm
RUN --mount=type=cache,id=kvm-idf-552,target=/cache,sharing=locked \
    /opt/esp/entrypoint.sh bash /usr/local/bin/build-kvm

FROM build AS lab
RUN set -eu; curl -fsSL --retry 3 'https://github.com/espressif/esp-emulator/releases/download/v1.6.0/esp-emu-1.6.0-x86_64-unknown-linux-gnu.tar.gz' -o /tmp/esp-emu.tgz; \
    echo '702c6b3e10eeca2634c4a760cb7f03997a47cbf30c58fc155c95f7b610402dec  /tmp/esp-emu.tgz' | sha256sum -c -; \
    tar -xzf /tmp/esp-emu.tgz --strip-components=1 -C /usr/local/bin; \
    rm /tmp/esp-emu.tgz; esp-emu --version
COPY docker/firmware/cosim.sh /usr/local/bin/install-cosim
RUN bash /usr/local/bin/install-cosim
ENV PYTHONPATH=/opt/kvm
COPY docker/firmware/fixture.sh /usr/local/bin/fixture
COPY tests/pmf_station.c tests/
RUN --mount=type=cache,id=kvm-idf-552,target=/cache,sharing=locked \
    /opt/esp/entrypoint.sh bash /usr/local/bin/fixture

FROM lab AS simulator
COPY tests/emulation.py tests/
ENTRYPOINT ["python3", "-u", "tests/emulation.py", "--console"]

FROM simulator AS checks
COPY scripts/bench.py scripts/
COPY tests/ tests/
RUN --network=none --mount=type=tmpfs,target=/tmp \
    /opt/esp/entrypoint.sh bash -ec 'bash tests/run.sh && bash tests/channel.sh && python tests/bench.py && python -u tests/emulation.py'

FROM scratch AS artifacts
COPY --from=checks /work/dist/firmware/ /firmware/
COPY --from=checks /work/dist/emulation.json /emulation.json
