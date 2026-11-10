# All build args — defined once at the top.
# CI can override BUILDER_PREFIX/BUILDER_TAG to pull a cached builder from a registry.
ARG BUILD_IMAGE=quay.io/almalinuxorg/almalinux:10.1-20260129
ARG RUNTIME_IMAGE=quay.io/almalinuxorg/10-micro:10.1-20260129
ARG BASE_BUILDER_IMAGE=
ARG BUILDER_PREFIX=
ARG BUILDER_TAG=
ARG VCPKG_REPO=https://github.com/microsoft/vcpkg.git
ARG VCPKG_REF=56bb2411609227288b70117ead2c47585ba07713

# ---- Dev ----
FROM ${BUILD_IMAGE} AS dev

ARG VCPKG_REPO
ARG VCPKG_REF

RUN dnf install -y \
        binutils \
        bison \
        ca-certificates \
        clang-tools-extra \
        cmake \
        curl \
        doxygen \
        gcc \
        gcc-c++ \
        git \
        graphviz \
        make \
        ninja-build \
        perl \
        pkgconf-pkg-config \
        python3 \
        tar \
        unzip \
        zip \
    && dnf clean all

RUN git clone "${VCPKG_REPO}" /opt/vcpkg \
    && git -C /opt/vcpkg switch --detach "${VCPKG_REF}" \
    && /opt/vcpkg/bootstrap-vcpkg.sh -disableMetrics \
    && chmod -R a+rwX /opt/vcpkg

ENV VCPKG_ROOT=/opt/vcpkg \
    VCPKG_DISABLE_METRICS=1 \
    PATH="/opt/vcpkg:${PATH}"

# ---- Dependencies (Compiled vcpkg packages) ----
FROM dev AS deps
WORKDIR /build

COPY vcpkg.json ./
RUN /opt/vcpkg/vcpkg install --clean-after-build --x-install-root=/build/vcpkg_installed \
    && chmod -R a+rwX /opt/vcpkg /build \
    && rm -rf /opt/vcpkg/buildtrees /opt/vcpkg/downloads /opt/vcpkg/packages

# ---- Builder Base (Resolves to pre-compiled base or compiled deps) ----
FROM ${BASE_BUILDER_IMAGE:-deps} AS builder-base

# ---- Builder (Compiles application) ----
FROM builder-base AS builder
WORKDIR /build

COPY Makefile CMakeLists.txt README.md LICENSE INTENT.md CONTRIBUTING.md ./
COPY scripts/ scripts/
COPY src/ src/
COPY tests/ tests/
COPY vendor/ vendor/

RUN scripts/validate_ir_mel.sh vendor/libs/libir_mel.so

RUN cmake -S . -B build -G Ninja \
        -DCMAKE_BUILD_TYPE=Release \
        -DCMAKE_TOOLCHAIN_FILE=/opt/vcpkg/scripts/buildsystems/vcpkg.cmake \
        -DVCPKG_INSTALLED_DIR=/build/vcpkg_installed \
    && cmake --build build \
    && cmake --build build --target docs \
    && python3 scripts/generate_licenses.py \
    && chmod -R a+rwX /opt/vcpkg /build \
    && rm -rf /opt/vcpkg/buildtrees

# ---- Builder Cache ----
FROM ${BUILDER_PREFIX}builder${BUILDER_TAG} AS builder-cache

# ---- Runtime ----
FROM ${RUNTIME_IMAGE} AS runtime

RUN echo 'app:x:1000:1000::/home/app:/bin/sh' >> /etc/passwd \
    && echo 'app:x:1000:' >> /etc/group \
    && mkdir -p /home/app /etc/ir-search-and-track \
    && chown 1000:1000 /home/app

COPY --from=builder-cache /lib64/libstdc++.so.6* /lib64/
COPY --from=builder-cache /lib64/libatomic.so.1* /lib64/
COPY --from=builder-cache /build/build/ir-search-and-track /usr/local/bin/ir-search-and-track
COPY --from=builder-cache /build/build/ir-mel-dlopen-smoke /usr/local/bin/ir-mel-dlopen-smoke
COPY --from=builder-cache /build/vendor/libs/libir_mel.so /usr/lib64/
COPY config/default.json /etc/ir-search-and-track/config.json
COPY config/ir_mel_registry.json /etc/ir-search-and-track/ir_mel_registry.json
COPY config/provider.json /etc/ir-search-and-track/provider.json

USER 1000
WORKDIR /home/app
ENTRYPOINT ["/usr/local/bin/ir-search-and-track"]
CMD ["--config", "/etc/ir-search-and-track/config.json"]
