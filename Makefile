# IR Search and Track build/test entry points.
#
# Canonical local validation targets:
# - `make check`     -> `make dev-check` for incremental source-mounted checks.
# - `make gate-fast` -> `make dev-gate-fast` for fast source-mounted checks plus tests.
# - `make gate`      -> `make dev-gate` for full source-mounted validation with persistent caches.
#
# Target families:
# - host-*  run directly on the host or inside the CI toolchain image.
# - image-* run against project builder/runtime images without source mounts.
# - dev-*   run inside the dev image with source and cache volumes mounted.

VCPKG_ROOT ?= /opt/vcpkg
CMAKE_TOOLCHAIN_FILE ?= $(VCPKG_ROOT)/scripts/buildsystems/vcpkg.cmake
CMAKE_BUILD_TYPE ?= Debug
CMAKE_CONFIGURE := cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=$(CMAKE_BUILD_TYPE) -DCMAKE_TOOLCHAIN_FILE=$(CMAKE_TOOLCHAIN_FILE)

CMD_BUILD := $(MAKE) ir-mel-artifact-validate && $(CMAKE_CONFIGURE) && cmake --build build
CMD_TEST := $(CMD_BUILD) && ctest --test-dir build --output-on-failure
CMD_TEST_FAST := $(CMD_TEST)
CMD_FMT := find src tests scripts \( -name '*.hpp' -o -name '*.cpp' \) | xargs clang-format -i
CMD_FMT_CHECK := find src tests scripts \( -name '*.hpp' -o -name '*.cpp' \) | xargs clang-format --dry-run --Werror
CMD_CHECK_FAST := $(CMD_FMT_CHECK) && $(CMD_BUILD)
CMD_CHECK := $(CMD_CHECK_FAST)
CMD_AUDIT := test -f LICENSE && test -f README.md
CMD_LICENSES := python3 scripts/generate_licenses.py
CMD_DOCS := $(CMAKE_CONFIGURE) && cmake --build build --target docs

SQUALL_MEL_VERSION ?= v2026.09.01
SQUALL_MEL_REGISTRY ?= registry.gitlab.com/open-arsenal/ams-gra/hello-world-sk/sensors/squall
SQUALL_OPTICAL_IMAGE ?= $(SQUALL_MEL_REGISTRY)/ir:$(SQUALL_MEL_VERSION)
SQUALL_COULOIR_IMAGE ?= $(SQUALL_MEL_REGISTRY)/couloir:$(SQUALL_MEL_VERSION)
IR_MEL_RUNTIME_LIBRARY_PATH := vendor/libs/libir_mel.so
IR_MEL_LIBRARY_PATH ?= $(IR_MEL_RUNTIME_LIBRARY_PATH)
SQUALL_MEL_PACKAGE_API_URL ?= $(if $(CI_API_V4_URL),$(CI_API_V4_URL),https://gitlab.com/api/v4)
SQUALL_MEL_PACKAGE_PROJECT ?= open-arsenal%2Fams-gra%2Fhello-world-sk%2Fsensors%2Fsquall
SQUALL_MEL_PACKAGE_NAME ?= squall
SQUALL_MEL_PACKAGE_URL ?= $(SQUALL_MEL_PACKAGE_API_URL)/projects/$(SQUALL_MEL_PACKAGE_PROJECT)/packages/generic/$(SQUALL_MEL_PACKAGE_NAME)/$(SQUALL_MEL_VERSION)/libsquall_ir_mel.so

# ---- Canonical validation aliases ----
deps:
	@mkdir -p vendor/ams-interfaces
	@if [ ! -d "vendor/ams-interfaces/mel" ]; then 		git clone https://gitlab.com/open-arsenal/ams-gra/hello-world-sk/interfaces/common-mel.git vendor/ams-interfaces/mel; 	fi
	@if [ ! -d "vendor/ams-interfaces/irmel" ]; then 		git clone https://gitlab.com/open-arsenal/ams-gra/hello-world-sk/interfaces/ir-mel.git vendor/ams-interfaces/irmel; 	fi
	@if [ ! -d "vendor/ams-interfaces/irmel/ams-math" ]; then 		git clone https://gitlab.com/open-arsenal/ams-gra/hello-world-sk/libraries/ams-math.git vendor/ams-interfaces/irmel/ams-math; 	fi

.PHONY: gate gate-fast integration-gate build build-no-cache clean build-dev build-builder \
	test test-fast check check-fast fmt fmt-check \
	ir-mel-artifact-validate ir-mel-runtime-artifact-path-check ir-mel-runtime-artifact-validate integration-smoke \
	host-gate host-gate-fast host-build host-test host-test-fast host-check host-check-fast host-fmt host-fmt-check host-clean \
	image-gate image-build image-build-no-cache image-clean image-build-dev image-build-builder image-test image-check image-runtime-smoke \
	compose-up compose-build-up compose-dev-up \
	dev dev-gate dev-gate-fast dev-build dev-test dev-test-fast dev-check dev-check-fast dev-fmt dev-fmt-check

gate:
	$(MAKE) dev-gate

integration-gate:
	$(MAKE) gate
	$(MAKE) ir-mel-artifact-validate
	$(MAKE) integration-smoke

gate-fast:
	$(MAKE) dev-gate-fast

build:
	$(MAKE) image-build

build-no-cache:
	$(MAKE) image-build-no-cache

clean:
	$(MAKE) image-clean
	$(MAKE) host-clean

build-dev:
	$(MAKE) image-build-dev

build-builder:
	$(MAKE) image-build-builder

test:
	$(MAKE) image-test

test-fast:
	$(MAKE) dev-test-fast

check:
	$(MAKE) dev-check

check-fast:
	$(MAKE) dev-check-fast

fmt:
	$(MAKE) dev-fmt

fmt-check:
	$(MAKE) dev-fmt-check

ir-mel-artifact-validate:
	scripts/validate_ir_mel.sh "$(IR_MEL_LIBRARY_PATH)"

ir-mel-runtime-artifact-path-check:
	@if [ "$(IR_MEL_LIBRARY_PATH)" != "$(IR_MEL_RUNTIME_LIBRARY_PATH)" ]; then \
		echo "ERROR: runtime image builds require IR_MEL_LIBRARY_PATH=$(IR_MEL_RUNTIME_LIBRARY_PATH)" >&2; \
		echo "Copy the IR MEL artifact to the canonical build-context path before image packaging." >&2; \
		exit 1; \
	fi

ir-mel-runtime-artifact-validate: ir-mel-runtime-artifact-path-check
	scripts/validate_ir_mel.sh "$(IR_MEL_RUNTIME_LIBRARY_PATH)"

integration-smoke: dev-build
	ARTIFACTS_DIR="$(CURDIR)/build/integration-smoke" \
	WORKSPACE_DIR="$(CURDIR)" \
	BUILD_VOL="$(BUILD_VOL)" \
	IRST_DEV_IMAGE="$(DEV_IMG)" \
	SQUALL_OPTICAL_IMAGE="$(SQUALL_OPTICAL_IMAGE)" \
	SQUALL_COULOIR_IMAGE="$(SQUALL_COULOIR_IMAGE)" \
	IR_MEL_LIBRARY_PATH="$(IR_MEL_LIBRARY_PATH)" \
	python3 tests/integration-smoke/run.py

# ---- Host / CI-image targets ----
.PHONY: host-gate host-gate-fast host-build host-test host-test-fast host-check host-check-fast host-fmt host-fmt-check host-audit host-licenses host-docs host-clean

host-gate: host-test host-check
host-gate-fast: host-test-fast host-check-fast

host-build:
	$(CMD_BUILD)

host-test:
	$(CMD_TEST)

host-test-fast:
	$(CMD_TEST_FAST)

host-check:
	$(CMD_CHECK)

host-check-fast:
	$(CMD_CHECK_FAST)

host-fmt:
	$(CMD_FMT)

host-fmt-check:
	$(CMD_FMT_CHECK)

host-audit:
	$(CMD_AUDIT)

host-licenses:
	$(CMD_LICENSES)

host-docs:
	$(CMD_DOCS)

host-clean:
	rm -rf build

# ---- Container Runtime ----
CONTAINER_RT := $(shell command -v podman 2>/dev/null || command -v docker 2>/dev/null)
CONTAINER_FORMAT_ARG := $(if $(findstring podman,$(CONTAINER_RT)),--format docker,)
COMPOSE ?= podman-compose

# ---- Image Tagging ----
IMAGE_NAME ?= registry.gitlab.com/open-arsenal/ams-gra/hello-world-sk/skills/ir-search-and-track

ifdef CI
COMMIT_SHA := $(shell git rev-parse --short HEAD)
BRANCH := $(shell git rev-parse --abbrev-ref HEAD | sed 's/[^a-zA-Z0-9._-]/-/g')
TAG := $(COMMIT_SHA)
else
TAG := latest
endif

RUNTIME_IMG := $(IMAGE_NAME):$(TAG)
DEV_IMG := $(IMAGE_NAME)/dev:$(TAG)
BUILDER_IMG := $(IMAGE_NAME)/builder:$(TAG)
IRST_IMAGE ?= $(RUNTIME_IMG)

# Persistent local caches for faster incremental rebuilds.
CACHE_KEY ?= ir-search-and-track
BUILD_VOL := $(CACHE_KEY)-build
VCPKG_DOWNLOADS_VOL := $(CACHE_KEY)-vcpkg-downloads
DEV_RUN_ARGS := --rm \
	-v $(CURDIR):/workspace:Z \
	-v $(BUILD_VOL):/workspace/build \
	-v $(VCPKG_DOWNLOADS_VOL):/opt/vcpkg/downloads \
	-w /workspace
IMAGE_RUN_ARGS := --rm -w /build

# ---- Image-backed targets (no source mounts) ----
.PHONY: image-gate image-build image-build-no-cache image-clean image-build-dev image-build-builder image-test image-check

image-gate: ir-mel-runtime-artifact-validate image-test image-check image-build image-runtime-smoke

image-build: ir-mel-runtime-artifact-validate deps
	$(CONTAINER_RT) build $(CONTAINER_FORMAT_ARG) --target runtime -t $(RUNTIME_IMG) -f Containerfile .
ifdef CI
	$(CONTAINER_RT) tag $(RUNTIME_IMG) $(IMAGE_NAME):$(BRANCH)
	@if [ "$(BRANCH)" = "main" ]; then $(CONTAINER_RT) tag $(RUNTIME_IMG) $(IMAGE_NAME):latest; fi
endif

image-build-no-cache: ir-mel-runtime-artifact-validate
	$(CONTAINER_RT) build $(CONTAINER_FORMAT_ARG) --no-cache --target runtime -t $(RUNTIME_IMG) -f Containerfile .

image-clean:
	$(CONTAINER_RT) images --filter "reference=$(IMAGE_NAME)" -q | sort -u | xargs -r $(CONTAINER_RT) rmi -f
	$(CONTAINER_RT) images --filter "reference=$(IMAGE_NAME)/dev" -q | sort -u | xargs -r $(CONTAINER_RT) rmi -f
	$(CONTAINER_RT) images --filter "reference=$(IMAGE_NAME)/builder" -q | sort -u | xargs -r $(CONTAINER_RT) rmi -f
	$(CONTAINER_RT) volume rm -f $(BUILD_VOL) $(VCPKG_DOWNLOADS_VOL)

image-build-dev: deps
	$(CONTAINER_RT) build $(CONTAINER_FORMAT_ARG) --target dev -t $(DEV_IMG) -f Containerfile .

image-build-builder: deps
	$(CONTAINER_RT) build $(CONTAINER_FORMAT_ARG) --target builder -t $(BUILDER_IMG) -f Containerfile .

image-test: image-build-builder
	$(CONTAINER_RT) run $(IMAGE_RUN_ARGS) $(BUILDER_IMG) sh -c "ctest --test-dir build --output-on-failure"

image-check: image-build-builder
	$(CONTAINER_RT) run $(IMAGE_RUN_ARGS) $(BUILDER_IMG) sh -c "cmake --build build"

image-runtime-smoke: image-build
	$(CONTAINER_RT) run --rm --entrypoint /usr/local/bin/ir-mel-dlopen-smoke $(RUNTIME_IMG) /usr/lib64/libir_mel.so

compose-up:
	$(COMPOSE) up

compose-build-up:
	$(COMPOSE) -f compose.yaml -f compose.build.yaml up --build

compose-dev-up:
	$(COMPOSE) -f compose.yaml -f compose.dev.yaml up --build

# ---- Development targets (source-mounted local iteration) ----
.PHONY: dev dev-gate dev-gate-fast dev-build dev-test dev-test-fast dev-check dev-check-fast dev-fmt dev-fmt-check dev-audit dev-licenses dev-docs

dev-gate: dev-test dev-check
dev-gate-fast: dev-test-fast dev-check-fast

dev: image-build-dev
	$(CONTAINER_RT) run --rm -it $(DEV_RUN_ARGS) $(DEV_IMG) $(ARGS)

dev-build: image-build-dev
	$(CONTAINER_RT) run $(DEV_RUN_ARGS) $(DEV_IMG) sh -c "$(CMD_BUILD)"

dev-test: image-build-dev
	$(CONTAINER_RT) run $(DEV_RUN_ARGS) $(DEV_IMG) sh -c "$(CMD_TEST)"

dev-test-fast: image-build-dev
	$(CONTAINER_RT) run $(DEV_RUN_ARGS) $(DEV_IMG) sh -c "$(CMD_TEST_FAST)"

dev-check: image-build-dev
	$(CONTAINER_RT) run $(DEV_RUN_ARGS) $(DEV_IMG) sh -c "$(CMD_CHECK)"

dev-check-fast: image-build-dev
	$(CONTAINER_RT) run $(DEV_RUN_ARGS) $(DEV_IMG) sh -c "$(CMD_CHECK_FAST)"

dev-fmt: image-build-dev
	$(CONTAINER_RT) run $(DEV_RUN_ARGS) $(DEV_IMG) sh -c "$(CMD_FMT)"

dev-fmt-check: image-build-dev
	$(CONTAINER_RT) run $(DEV_RUN_ARGS) $(DEV_IMG) sh -c "$(CMD_FMT_CHECK)"

dev-audit: image-build-dev
	$(CONTAINER_RT) run $(DEV_RUN_ARGS) $(DEV_IMG) sh -c "$(CMD_AUDIT)"

dev-licenses: image-build-dev
	$(CONTAINER_RT) run $(DEV_RUN_ARGS) $(DEV_IMG) sh -c "$(CMD_LICENSES)"

dev-docs: image-build-dev
	$(CONTAINER_RT) run $(DEV_RUN_ARGS) $(DEV_IMG) sh -c "$(CMD_DOCS)"
