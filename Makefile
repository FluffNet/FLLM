# Modified by FluffNet LLC, 2026-10-27 through 2026-10-29; see MODIFICATIONS.txt in the FLLM source root.
CMAKE ?= cmake
BUILD_DIR ?= build
JOBS ?= 2

.PHONY: all configure build fakeroot check-translations
.DEFAULT_GOAL := all

all: build

configure:
	@test "$$(uname -s)" = Linux || { echo 'Run make fakeroot on Fluff Linux/Arch Linux.' >&2; exit 1; }
	"$(CMAKE)" "-DFLLM_SOURCE_DIR=$(CURDIR)" "-DFLLM_BUILD_DIR=$(BUILD_DIR)" -DFLLM_VALIDATE_ONLY=ON -P cmake/StagePackage.cmake
	"$(CMAKE)" -S . -B "$(BUILD_DIR)" -DCMAKE_BUILD_TYPE=Release \
		-DCMAKE_INSTALL_PREFIX=/usr -DKDE_INSTALL_LIBDIR=lib \
		-DKDE_INSTALL_SYSCONFDIR=/etc -DKDE_INSTALL_LOCALSTATEDIR=/var \
		-DCONFIG_FILE=/etc/FLLM.conf -DCONFIG_DIR=/etc/FLLM \
		-DPLASMALOGIN_CONFIG_FILE=/etc/FLLM.conf -DPLASMALOGIN_CONFIG_DIR=/etc/FLLM \
		-DSYSTEM_CONFIG_DIR=/usr/lib/FLLM/FLLM.conf.d \
		-DPLASMALOGIN_SYSTEM_CONFIG_DIR=/usr/lib/FLLM/FLLM.conf.d \
		-DPLASMALOGIN_SYSTEM_CONFIG_FILE=/usr/lib/FLLM/defaults.conf \
		-DSTATE_DIR=/var/lib/FLLM -DRUNTIME_DIR=/run/FLLM \
		-DPAM_OS_CONFIGURATION=arch -DBUILD_TESTING=OFF

	"$(CMAKE)" "-DFLLM_SOURCE_DIR=$(CURDIR)" "-DFLLM_BUILD_DIR=$(abspath $(BUILD_DIR))" -DFLLM_PREPARE_SOURCE=ON -P cmake/SourcePackage.cmake

build: configure
	"$(CMAKE)" --build "$(BUILD_DIR)" --parallel "$(JOBS)"

fakeroot: build
	"$(CMAKE)" "-DFLLM_SOURCE_DIR=$(CURDIR)" "-DFLLM_BUILD_DIR=$(BUILD_DIR)" -P cmake/StagePackage.cmake

check-translations:
	python3 tests/translations/check.py
