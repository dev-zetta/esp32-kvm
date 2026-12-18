FROM node:24.14.1-bookworm-slim@sha256:b506e7321f176aae77317f99d67a24b272c1f09f1d10f1761f2773447d8da26c AS node
FROM rust:1.100.0-slim-bookworm@sha256:bb875b0f8ce726053e259034848c471840e96bfe591fd52556178ae9a05e6126 AS build

ENV CI=true CARGO_BUILD_JOBS=3 CARGO_TARGET_DIR=/cache/target \
    PLAYWRIGHT_BROWSERS_PATH=/opt/browsers
RUN apt-get -o Acquire::Retries=3 update && \
    apt-get -o Acquire::Retries=3 install -y --no-install-recommends \
        build-essential pkg-config libwebkit2gtk-4.1-dev libssl-dev libudev-dev \
        librsvg2-dev libxdo-dev libayatana-appindicator3-dev file \
        rpm cpio libasound2 libnss3 libgbm1 fonts-liberation \
    && rm -rf /var/lib/apt/lists/*
COPY --from=node /usr/local/bin/node /usr/local/bin/node
COPY --from=node /usr/local/lib/node_modules/npm /usr/local/lib/node_modules/npm
RUN ln -s ../lib/node_modules/npm/bin/npm-cli.js /usr/local/bin/npm
WORKDIR /work/desktop
COPY desktop/package.json desktop/package-lock.json ./
RUN --mount=type=cache,id=esp32-kvm-npm,target=/root/.npm,sharing=locked \
    npm ci --no-audit --no-fund && ./node_modules/.bin/playwright install --only-shell chromium
COPY desktop/ ./
COPY LICENSE /work/LICENSE
RUN --network=none npm test
COPY --from=firmware /master/ /work/dist/firmware/master/
COPY --from=firmware /receiver/ /work/dist/firmware/receiver/
COPY --from=firmware /bluetooth/ /work/dist/firmware/bluetooth/
COPY docker/desktop/package.sh /work/
RUN --mount=type=cache,id=esp32-kvm-crates,target=/usr/local/cargo/registry,sharing=locked \
    --mount=type=cache,id=esp32-kvm-target,target=/cache/target,sharing=locked \
    bash /work/package.sh

FROM node AS verify
RUN apt-get -o Acquire::Retries=3 update && \
    apt-get -o Acquire::Retries=3 install -y --no-install-recommends libarchive-tools \
    && rm -rf /var/lib/apt/lists/*
COPY --from=build /out/ /out/
COPY --from=build /work/dist/firmware/ /work/dist/firmware/
COPY docker/desktop/verify.mjs /work/
RUN --network=none cd /out && \
    dpkg-deb -x esp32-kvm.deb /tmp/deb && \
    bsdtar -xOf esp32-kvm.rpm './usr/bin/esp32-kvm' > /tmp/esp32-kvm && \
    node /work/verify.mjs /tmp/deb/usr/bin/esp32-kvm && \
    node /work/verify.mjs /tmp/esp32-kvm && \
    sha256sum esp32-kvm.deb esp32-kvm.rpm > SHA256SUMS && \
    rm -rf /tmp/deb /tmp/esp32-kvm

FROM scratch AS artifacts
COPY --from=verify /out/ /
