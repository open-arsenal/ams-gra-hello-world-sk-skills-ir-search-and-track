# All build args — defined once at the top.
# CI can override BUILDER_PREFIX/BUILDER_TAG to pull a cached builder from a registry.
ARG BUILD_IMAGE=quay.io/almalinuxorg/almalinux:10.2-20261114
ARG RUNTIME_IMAGE=quay.io/almalinuxorg/10-micro:10.2-20261114
ARG DEV_BASE_IMAGE=dev
ARG BASE_BUILDER_IMAGE=
ARG BUILDER_PREFIX=
ARG BUILDER_TAG=
ARG VCPKG_REPO=https://github.com/microsoft/vcpkg.git
ARG VCPKG_REF=9e593bb18ea69cc5095e012465dcd675a822ed0d
ARG CI_SERVER_FQDN=gitlab.com
ARG CI_REGISTRY=registry.gitlab.com
ARG HELLO_WORLD_SK_NAMESPACE=open-arsenal/ams-gra/hello-world-sk
ARG SQUALL_MEL_VERSION=v2026.11.01
ARG SQUALL_MEL_IMAGE=${CI_REGISTRY}/${HELLO_WORLD_SK_NAMESPACE}/sensors/squall/oms-ir-adapter:${SQUALL_MEL_VERSION}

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
    && /opt/vcpkg/vcpkg fetch cmake > /dev/null \
    && find /opt/vcpkg/downloads -maxdepth 1 -type f -delete \
    && chmod -R a+rwX /opt/vcpkg

ENV VCPKG_ROOT=/opt/vcpkg \
    VCPKG_DISABLE_METRICS=1 \
    PATH="/opt/vcpkg:${PATH}"

# ---- Dependencies (Compiled vcpkg packages + AMS interfaces) ----
FROM ${DEV_BASE_IMAGE} AS deps
WORKDIR /build

COPY vcpkg.json ./
# Optional vcpkg binary cache sources; CI builds deps with --omit-history.
ARG VCPKG_BINARY_SOURCES="clear"
RUN /opt/vcpkg/vcpkg install --clean-after-build --x-install-root=/build/vcpkg_installed \
    && rm -rf /opt/vcpkg/buildtrees /opt/vcpkg/packages \
    && find /opt/vcpkg/downloads -maxdepth 1 -type f -delete \
    && chmod -R a+rwX /build

ARG CI_SERVER_FQDN
ARG HELLO_WORLD_SK_NAMESPACE
ARG IR_MEL_REPO=https://${CI_SERVER_FQDN}/${HELLO_WORLD_SK_NAMESPACE}/interfaces/ir-mel.git
ARG IR_MEL_REF=v2026.11.01
ARG COMMON_MEL_REPO=https://${CI_SERVER_FQDN}/${HELLO_WORLD_SK_NAMESPACE}/interfaces/common-mel.git
ARG COMMON_MEL_REF=v2026.11.01
ARG AMS_MATH_REPO=https://${CI_SERVER_FQDN}/${HELLO_WORLD_SK_NAMESPACE}/libraries/ams-math.git
ARG AMS_MATH_REF=v2026.11.01

RUN rm -rf /build/vendor/ams-interfaces \
    && mkdir -p /build/vendor/ams-interfaces/irmel /build/vendor/ams-interfaces/mel \
    && git -C /build/vendor/ams-interfaces/irmel init --initial-branch=main \
    && git -C /build/vendor/ams-interfaces/irmel remote add origin "${IR_MEL_REPO}" \
    && git -C /build/vendor/ams-interfaces/irmel fetch --depth 1 origin "${IR_MEL_REF}" \
    && git -C /build/vendor/ams-interfaces/irmel checkout --detach FETCH_HEAD \
    && rm -rf /build/vendor/ams-interfaces/irmel/.git \
    && git -C /build/vendor/ams-interfaces/mel init --initial-branch=main \
    && git -C /build/vendor/ams-interfaces/mel remote add origin "${COMMON_MEL_REPO}" \
    && git -C /build/vendor/ams-interfaces/mel fetch --depth 1 origin "${COMMON_MEL_REF}" \
    && git -C /build/vendor/ams-interfaces/mel checkout --detach FETCH_HEAD \
    && rm -rf /build/vendor/ams-interfaces/mel/.git \
    && mkdir -p /build/vendor/ams-interfaces/irmel/ams-math \
    && git -C /build/vendor/ams-interfaces/irmel/ams-math init --initial-branch=main \
    && git -C /build/vendor/ams-interfaces/irmel/ams-math remote add origin "${AMS_MATH_REPO}" \
    && git -C /build/vendor/ams-interfaces/irmel/ams-math fetch --depth 1 origin "${AMS_MATH_REF}" \
    && git -C /build/vendor/ams-interfaces/irmel/ams-math checkout --detach FETCH_HEAD \
    && rm -rf /build/vendor/ams-interfaces/irmel/ams-math/.git \
    && chmod -R a+rwX /build/vendor

# ---- Builder Base (Resolves to pre-compiled base or compiled deps) ----
FROM ${BASE_BUILDER_IMAGE:-deps} AS builder-base

# ---- Squall IR MEL Provider ----
FROM ${SQUALL_MEL_IMAGE} AS squall-mel

# ---- Builder (Compiles application) ----
FROM builder-base AS builder
WORKDIR /build

COPY Makefile CMakeLists.txt Doxyfile.in README.md LICENSE INTENT.md CONTRIBUTING.md ./
COPY config/ config/
COPY docs/ docs/
COPY scripts/ scripts/
COPY src/ src/
COPY tests/ tests/
COPY --from=squall-mel /usr/lib64/libsquall_ir_mel.so /build/vendor/libs/libir_mel.so

RUN scripts/validate_ir_mel.sh vendor/libs/libir_mel.so \
    && cmake -S . -B build -G Ninja \
        -DCMAKE_BUILD_TYPE=Release \
        -DCMAKE_TOOLCHAIN_FILE=/opt/vcpkg/scripts/buildsystems/vcpkg.cmake \
        -DVCPKG_INSTALLED_DIR=/build/vcpkg_installed \
        -DVCPKG_MANIFEST_INSTALL=OFF \
    && cmake --build build \
    && cmake --build build --target docs \
    && python3 scripts/generate_licenses.py \
    && chmod -R a+rwX /build/build /build/docs /build/THIRD_PARTY_LICENSES.html /build/vendor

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
ENV IR_SEARCH_SKILL_HEALTH_ADDRESS=0.0.0.0
EXPOSE 21328

HEALTHCHECK --interval=5s --timeout=2s --start-period=15s --retries=3 \
  CMD ["/usr/local/bin/ir-search-and-track", "--health-check"]

ENTRYPOINT ["/usr/local/bin/ir-search-and-track"]
CMD ["--config", "/etc/ir-search-and-track/config.json"]
