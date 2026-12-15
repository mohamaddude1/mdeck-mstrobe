# MDeck MStrobe v0.4.1. Native QNX program: Diag is native-only (module/guest
# Diag::init fails). Bridge 1.20, touch optional, signed policy
# 40:read+control+drive,43:read+control+drive,44:read+control+drive:
# NO moving-car gate - patterns/manual can start and continue while
# moving (legality/distraction = user responsibility; no park-warning
# UI). No car-data requirement. STOP/exit/pause/watchdog hand-back
# ungated. Desktop simulator renderer = host build with mock car
# (sim only, never in the car binary).
# Community layout: clone the NBTFoundry SDK as ../sdk (pinned in
# release/sdk.ref) and unpack the NBT toolchain as ../nbt-toolchain,
# or override either path, e.g.
#   make qnx NBT_SDK_DIR=/path/to/sdk NBT_TOOLCHAIN=/path/to/toolchain
NBT_SDK_DIR ?= ../sdk
NBT_TOOLCHAIN ?= $(NBT_SDK_DIR)/toolchain/nbt-toolchain-1.3.0
# Absolute: the SDK sub-make runs in the SDK dir, relative paths break there.
override NBT_SDK_DIR := $(abspath $(NBT_SDK_DIR))
override NBT_TOOLCHAIN := $(abspath $(NBT_TOOLCHAIN))
NBT_SDK_BUILD_DIR := $(abspath build)/sdk
include $(NBT_SDK_DIR)/nbt-sdk.mk

CC ?= gcc
CXX ?= g++
export TMPDIR := $(abspath build)
$(shell mkdir -p build screenshots)
HOST_CXXFLAGS := -O2 -std=c++11 -Wall -Wextra -fno-exceptions -fno-rtti \
	-Isrc $(NBT_SDK_INC) $(NBT_SDK_UI_INC)
VERSION ?= 0.4.1
# SEQ has no default: the signing coordinator assigns a sequence
# greater than the last signed build.
SEQ ?=

.PHONY: all test sim qnx libs-qnx package package-staging check clean icon
all: test sim qnx

# --- tests: exact frames + transport/no-gate + policy/package exactness ---
build/test: tests/test_mstrobe.c src/mstrobe.c src/mstrobe.h
	mkdir -p build
	$(CC) -std=c99 -Wall -Wextra -Werror -O2 -fsanitize=address,undefined \
		src/mstrobe.c tests/test_mstrobe.c -o $@
build/test-transport: tests/test_transport.cpp src/transport_map.hpp \
		src/mstrobe.h
	mkdir -p build
	$(CXX) -O2 -std=c++11 -Wall -Wextra -Isrc $< -o $@
build/test-settings: tests/test_settings.cpp src/settings.hpp \
		src/mstrobe.c src/mstrobe.h
	mkdir -p build
	$(CC) -std=c99 -O2 -Wall -Wextra -Isrc -c src/mstrobe.c \
		-o build/mstrobe-test.o
	$(CXX) -O2 -std=c++11 -Wall -Wextra -Isrc $< build/mstrobe-test.o -o $@
build/test-wheel: tests/test_wheel.cpp src/pages.hpp src/ui.hpp \
		src/settings.hpp src/mstrobe.h src/mstrobe.c
	mkdir -p build
	+@CPATH=$(abspath $(NBT_SDK_DIR))/third_party/OpenGL-Registry/api:$(abspath $(NBT_SDK_DIR))/third_party/EGL-Registry/api $(NBT_SDK_MAKE) $(UI_RENDER_LIBS) $(NBT_SDK_HOST_LIBS)
	$(CC) -std=c99 -O2 -Wall -Wextra -Isrc -c src/mstrobe.c \
		-o build/mstrobe-wheel-test.o
	$(CXX) $(HOST_CXXFLAGS) $< build/mstrobe-wheel-test.o \
		$(UI_RENDER_LIBS) $(NBT_SDK_HOST_LIBS) -lm -lpthread -o $@
test: build/test build/test-transport build/test-settings build/test-wheel
	./build/test
	./build/test-transport
	./build/test-settings
	./build/test-wheel
	python3 tests/test_policy.py

# --- desktop simulator: screenshot renders (real LVGL-kit pages, mock
# car). Renderer only: UI libs, no EGL/GLES/X11 dev needed. ---
UI_RENDER_LIBS := $(addprefix $(NBT_SDK_BUILD_DIR)/lib/,libnbt-ui-host.a \
	libnbt-ui-text-host.a libnbt-ui-fonts-host.a libnbt-lvgl-host.a)
build/sim-render: src/sim.cpp src/mstrobe.c src/*.hpp src/mstrobe.h
	mkdir -p build screenshots
	+@CPATH=$(abspath $(NBT_SDK_DIR))/third_party/OpenGL-Registry/api:$(abspath $(NBT_SDK_DIR))/third_party/EGL-Registry/api $(NBT_SDK_MAKE) $(UI_RENDER_LIBS)
	$(CC) -std=c99 -O2 -Wall -Wextra -Isrc -c src/mstrobe.c \
		-o build/mstrobe-sim.o
	$(CXX) $(HOST_CXXFLAGS) src/sim.cpp build/mstrobe-sim.o \
		$(UI_RENDER_LIBS) -lm -lpthread -o $@
sim: build/sim-render
	./build/sim-render screenshots
	python3 -c "from PIL import Image;import glob,os;[(Image.open(p).save(p[:-4]+'.png'),os.remove(p)) for p in glob.glob('screenshots/*.ppm')]"
	ls -l screenshots

# --- head unit: ordinary QNX 6.5 ARMv7 program, NBT toolchain, no SDP ---
libs-qnx: $(NBT_SDK_UI_QNX_LIBS)
	ls -l $(NBT_SDK_BUILD_DIR)/lib/*-qnx.a
build/obj/main-qnx.o: src/main.cpp src/*.hpp src/mstrobe.h
	mkdir -p build/obj
	$(NBT_QNX_CXX) $(NBT_QNX_CXXFLAGS) $(NBT_QNX_SDK_INC) $(NBT_SDK_INC) \
		$(NBT_SDK_UI_INC) -O2 -std=c++11 -Wall -Wextra \
		-fno-exceptions -fno-rtti -Isrc -c $< -o $@
build/obj/mstrobe-qnx.o: src/mstrobe.c src/mstrobe.h
	mkdir -p build/obj
	$(NBT_QNX_CC) $(NBT_QNX_CFLAGS) -O2 -std=c99 -Wall -Wextra \
		-Isrc -c $< -o $@
build/mdeck-mstrobe-qnx: build/obj/main-qnx.o build/obj/mstrobe-qnx.o \
		$(NBT_SDK_UI_QNX_LIBS)
	$(call nbt_qnx_link,$@,build/obj/main-qnx.o build/obj/mstrobe-qnx.o $(NBT_SDK_UI_QNX_LIBS),$(NBT_SDK_QNX_LDLIBS))
	file $@; ls -l $@
qnx: build/mdeck-mstrobe-qnx
	$(NBT_MOD_READELF) -h -d build/mdeck-mstrobe-qnx | head -n 30
	@$(NBT_LLVM_BIN)/llvm-nm -D --defined-only build/mdeck-mstrobe-qnx | \
		grep -qw kdMain && echo "OK: kdMain exported" \
		|| { echo "FAIL: kdMain NOT exported"; exit 1; }

check: test qnx
	@echo "check-static-init (app objects):"
	@if $(NBT_MOD_READELF) -S build/obj/main-qnx.o build/obj/mstrobe-qnx.o | \
			grep -E '\.init_array|\.ctors'; then \
		echo "FAIL: static constructors"; exit 1; \
	else echo "OK: no .init_array/.ctors in app objects"; fi

# --- packaging: signed .nbt needs NBT Manager tools/package.py + a
# signing key supplied by the signer at build time (APP_KEY has no
# default and no key is ever committed; no dev/HMAC signer).
# package-staging is the exact unsigned payload set; `make package
# MANAGER_DIR=... APP_KEY=... SEQ=...` produces the signed .nbt. ---
package-staging: qnx test
	mkdir -p build/package-staging/release
	cp build/mdeck-mstrobe-qnx build/package-staging/
	cp release/package.args release/icon.png release/sdk.ref \
		build/package-staging/release/
	cp README.md build/package-staging/
	cd build/package-staging && sha256sum mdeck-mstrobe-qnx \
		release/package.args release/icon.png > SHA256SUMS && cat SHA256SUMS
	@echo "UNSIGNED staging only - not installable until signed (.nbt)"
package: qnx
	@test -n "$(MANAGER_DIR)" -a -f "$(MANAGER_DIR)/tools/package.py" || { \
		echo "MANAGER_DIR with tools/package.py required (NBT Manager repo)"; \
		echo "unsigned payload: make package-staging"; exit 1; }
	@test -n "$(APP_KEY)" || { echo "APP_KEY (signing key, supplied by signer) required"; exit 1; }
	@test -n "$(SEQ)" || { echo "SEQ (coordinator-assigned) required"; exit 1; }
	python3 -c "import subprocess,sys; args=[l.strip() for l in \
		open('release/package.args') if l.strip() and not l.startswith('#')]; \
		sys.exit(subprocess.call([sys.executable, \
		'$(MANAGER_DIR)/tools/package.py'] + args + \
		['--version','$(VERSION)','--sequence','$(SEQ)', \
		 '--key','$(APP_KEY)','--output', \
		 'build/mdeck-mstrobe-$(VERSION).nbt', \
		 'build/mdeck-mstrobe-qnx']))"
	ls -l build/*.nbt

icon:
	python3 tools/make_icon.py

clean:
	rm -rf build
