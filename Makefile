# JASSUB.js - Makefile

# make - Build Dependencies and the JASSUB.js
BASE_DIR:=$(dir $(realpath $(firstword $(MAKEFILE_LIST))))

# The MODERN build enables SIMD flags which affect all compiled artifacts.
# Keep caches separate so legacy and modern builds can coexist.
ifeq (${MODERN},1)
	BUILD_VARIANT := modern
else
	BUILD_VARIANT := legacy
endif

BUILD_LIB_DIR := $(BASE_DIR)build/lib/$(BUILD_VARIANT)
DIST_DIR := $(BASE_DIR)dist/libraries/$(BUILD_VARIANT)

export CFLAGS = -O3 -flto -fvisibility=hidden -fno-rtti -fno-exceptions -fno-math-errno -pthread -mnontrapping-fptoint -msign-ext -mbulk-memory -mreference-types -ffast-math -matomics
export CXXFLAGS = $(CFLAGS)
export PKG_CONFIG_PATH = $(DIST_DIR)/lib/pkgconfig
export EM_PKG_CONFIG_PATH = $(PKG_CONFIG_PATH)

SIMD_ARGS = \
	-msimd128 \
	-msse \
	-msse2 \
	-msse3 \
	-mssse3 \
	-msse4 \
	-msse4.1 \
	-msse4.2 \
	-mavx \
	-mavx2 \
	-ftree-vectorize \
	-mfma \
	-mrelaxed-simd

# mimalloc is faster with SIMD and many threads, emmalloc is 30 to 80% slower there when small allocations dominate
# emmalloc keeps the heap 50 to 90 MB smaller, and without SIMD mimalloc is barely faster, so the legacy build uses emmalloc
# mimalloc before emsdk 7 aligned each 16 MB arena to 16 MB, which wasted half of the heap
ifeq (${MODERN},1)
	WORKER_NAME = jassub-worker-modern
	WORKER_ARGS = \
		-s MALLOC=mimalloc \
		$(SIMD_ARGS)

	override CFLAGS += $(SIMD_ARGS)
	override CXXFLAGS += $(SIMD_ARGS)

else
	WORKER_NAME = jassub-worker
	WORKER_ARGS = \
		-s MALLOC=emmalloc

endif

# Features libass does not use, remove a name to enable it again

# See lib/freetype/modules.cfg: old font formats, rasterizers, font cache and .Z/.bz2 fonts
# autofit and pshinter affect glyph metrics, gzip is needed for WOFF 1
FREETYPE_DISABLED_MODULES ?= \
	cid pfr type1 type42 winfonts pcf bdf \
	smooth raster svg sdf \
	cache lzw bzip2

# See lib/freetype/include/freetype/config/ftoption.h
# SVG and COLOR_LAYERS are for color emoji fonts, not ASS drawings
FREETYPE_DISABLED_OPTIONS ?= \
	FT_CONFIG_OPTION_SVG \
	TT_CONFIG_OPTION_COLOR_LAYERS \
	TT_CONFIG_OPTION_BDF \
	FT_CONFIG_OPTION_INCREMENTAL \
	FT_CONFIG_OPTION_ENVIRONMENT_PROPERTIES \
	FT_CONFIG_OPTION_USE_LZW

# See lib/harfbuzz/src/hb-config.hh
# HB_NO_AAT breaks some macOS fonts, HB_NO_LEGACY removes kerning from old fonts
HARFBUZZ_DISABLED_FEATURES ?= \
	HB_NO_CFF HB_NO_COLOR HB_NO_DRAW HB_NO_PAINT \
	HB_NO_MATH HB_NO_META HB_NO_METRICS HB_NO_NAME HB_NO_STYLE HB_NO_OT_FONT_GLYPH_NAMES \
	HB_NO_BUFFER_MESSAGE HB_NO_BUFFER_SERIALIZE HB_NO_BUFFER_VERIFY HB_NO_GETENV \
	HB_NO_FALLBACK_SHAPE

all: jassub
jassub: dist

.PHONY: all jassub dist FORCE

include functions.mk

# Rebuild only when a list changes
$(BUILD_LIB_DIR)/freetype.disabled: DISABLED = $(strip $(FREETYPE_DISABLED_MODULES) $(FREETYPE_DISABLED_OPTIONS))
$(BUILD_LIB_DIR)/harfbuzz.disabled: DISABLED = $(strip $(HARFBUZZ_DISABLED_FEATURES))
$(BUILD_LIB_DIR)/freetype.disabled $(BUILD_LIB_DIR)/harfbuzz.disabled: FORCE
	@mkdir -p $(BUILD_LIB_DIR)
	@echo '$(DISABLED)' | cmp -s - $@ || echo '$(DISABLED)' > $@

# FriBidi
$(BUILD_LIB_DIR)/fribidi/configure: lib/fribidi $(wildcard $(BASE_DIR)build/patches/fribidi/*.patch)
	$(call PREPARE_SRC_PATCHED,fribidi)
	cd $(BUILD_LIB_DIR)/fribidi && $(RECONF_AUTO)

$(DIST_DIR)/lib/libfribidi.a: $(BUILD_LIB_DIR)/fribidi/configure
	cd $(BUILD_LIB_DIR)/fribidi && \
	$(call CONFIGURE_AUTO) --disable-debug --disable-deprecated && \
	$(JASSUB_MAKE) -C lib/ fribidi-unicode-version.h && \
	$(JASSUB_MAKE) -C lib/ install && \
	$(JASSUB_MAKE) install-pkgconfigDATA

# Brotli
$(BUILD_LIB_DIR)/brotli/configured: lib/brotli $(wildcard $(BASE_DIR)build/patches/brotli/*.patch)
	$(call PREPARE_SRC_PATCHED,brotli)
	touch $(BUILD_LIB_DIR)/brotli/configured

$(DIST_DIR)/lib/libbrotlidec.a: $(DIST_DIR)/lib/libbrotlicommon.a
$(DIST_DIR)/lib/libbrotlicommon.a: $(BUILD_LIB_DIR)/brotli/configured
	cd $(BUILD_LIB_DIR)/brotli && \
	$(call CONFIGURE_CMAKE) -DBROTLI_DISABLE_TESTS=ON && \
	$(JASSUB_MAKE) install
	# Normalise static lib names
	cd $(DIST_DIR)/lib/ && \
	for lib in *-static.a ; do [ -e "$$lib" ] || continue ; mv "$$lib" "$${lib%-static.a}.a" ; done


# Freetype without Harfbuzz
$(BUILD_LIB_DIR)/freetype/configure: lib/freetype $(BUILD_LIB_DIR)/freetype.disabled $(wildcard $(BASE_DIR)build/patches/freetype/*.patch)
	$(call PREPARE_SRC_PATCHED,freetype)
	cd $(BUILD_LIB_DIR)/freetype && dos2unix -q modules.cfg include/freetype/config/ftoption.h
	cd $(BUILD_LIB_DIR)/freetype && for module in $(FREETYPE_DISABLED_MODULES); do \
		grep -q "_MODULES += $$module\$$" modules.cfg || { echo "FreeType has no module $$module"; exit 1; }; \
		sed -i "/_MODULES += $$module\$$/d" modules.cfg; \
	done
	cd $(BUILD_LIB_DIR)/freetype/include/freetype/config && for option in $(FREETYPE_DISABLED_OPTIONS); do \
		grep -q "^#define $$option\$$" ftoption.h || { echo "FreeType has no option $$option"; exit 1; }; \
		sed -i "/^#define $$option\$$/d" ftoption.h; \
	done
	cd $(BUILD_LIB_DIR)/freetype && $(RECONF_AUTO)

$(BUILD_LIB_DIR)/freetype/build_hb/dist_hb/lib/libfreetype.a: $(DIST_DIR)/lib/libbrotlidec.a $(BUILD_LIB_DIR)/freetype/configure
	cd $(BUILD_LIB_DIR)/freetype && \
		mkdir -p build_hb && \
		cd build_hb && \
		$(call CONFIGURE_AUTO,..) \
			--prefix="$$(pwd)/dist_hb" \
			--with-brotli=yes \
			--without-harfbuzz \
			--with-zlib=no \
			--with-png=no \
			--with-bzip2=no \
		&& \
		$(JASSUB_MAKE) install

# Harfbuzz
$(DIST_DIR)/lib/libharfbuzz.a: CFLAGS += -DHB_NO_PRAGMA_GCC_DIAGNOSTIC_ERROR
$(DIST_DIR)/lib/libharfbuzz.a: CXXFLAGS += -DHB_NO_PRAGMA_GCC_DIAGNOSTIC_ERROR
$(BUILD_LIB_DIR)/harfbuzz/configure: CFLAGS += -DHB_NO_PRAGMA_GCC_DIAGNOSTIC_ERROR
$(BUILD_LIB_DIR)/harfbuzz/configure: CXXFLAGS += -DHB_NO_PRAGMA_GCC_DIAGNOSTIC_ERROR

$(BUILD_LIB_DIR)/harfbuzz/configure: lib/harfbuzz $(wildcard $(BASE_DIR)build/patches/harfbuzz/*.patch)
	$(call PREPARE_SRC_PATCHED,harfbuzz)
	cd $(BUILD_LIB_DIR)/harfbuzz && $(RECONF_AUTO)

$(DIST_DIR)/lib/libharfbuzz.a: $(BUILD_LIB_DIR)/freetype/build_hb/dist_hb/lib/libfreetype.a $(BUILD_LIB_DIR)/harfbuzz/configure $(BUILD_LIB_DIR)/harfbuzz.disabled
	$(call PREPARE_SRC_PATCHED,harfbuzz)
	cd $(BUILD_LIB_DIR)/harfbuzz && $(RECONF_AUTO)
	cd $(BUILD_LIB_DIR)/harfbuzz && \
	EM_PKG_CONFIG_PATH=$(BUILD_LIB_DIR)/freetype/build_hb/dist_hb/lib/pkgconfig:$(PKG_CONFIG_PATH) \
	$(call CONFIGURE_AUTO) \
		--with-freetype \
		--with-glib=no \
		--with-cairo=no \
		--with-gobject=no \
		--with-icu=no \
		--with-graphite2=no \
		CPPFLAGS="$(addprefix -D,$(HARFBUZZ_DISABLED_FEATURES))" \
	&& \
	cd src && \
	$(JASSUB_MAKE) install-libLTLIBRARIES install-pkgincludeHEADERS install-pkgconfigDATA

# Freetype with Harfbuzz
# -Os is not measurably slower here, libass caches the glyphs
$(DIST_DIR)/lib/libfreetype.a: $(DIST_DIR)/lib/libharfbuzz.a $(DIST_DIR)/lib/libbrotlidec.a
	cd $(BUILD_LIB_DIR)/freetype && \
	EM_PKG_CONFIG_PATH=$(PKG_CONFIG_PATH):$(BUILD_LIB_DIR)/freetype/build_hb/dist_hb/lib/pkgconfig \
	$(call CONFIGURE_AUTO) \
		CFLAGS="$(CFLAGS) -Os" \
		--with-brotli=yes \
		--with-harfbuzz \
		--with-zlib=no \
		--with-png=no \
		--with-bzip2=no \
	&& \
	$(JASSUB_MAKE) install

# libass
# Depend on the source files, not the directory. Directory mtimes are not
# reliable on Windows, so source edits would not trigger a rebuild.
LIBASS_BUILD_FILES = \
	lib/libass/configure.ac \
	lib/libass/Makefile.am \
	lib/libass/libass/Makefile_library.am \
	lib/libass/libass/meson.build

LIBASS_SRC = $(wildcard \
	lib/libass/libass/*.c lib/libass/libass/*.h \
	lib/libass/libass/c/*.c lib/libass/libass/c/*.h \
	lib/libass/libass/x86/*.asm lib/libass/libass/x86/*.h \
	lib/libass/libass/aarch64/*.S lib/libass/libass/aarch64/*.h)

$(BUILD_LIB_DIR)/libass/configured: $(LIBASS_BUILD_FILES)
	cd lib/libass && $(RECONF_AUTO)
	$(call PREPARE_SRC_VPATH,libass)
	cd $(BUILD_LIB_DIR)/libass && \
	$(call CONFIGURE_AUTO,$(BASE_DIR)lib/libass) \
		--enable-large-tiles \
		--disable-fontconfig \
		--disable-require-system-font-provider \
		--enable-pthreads \
		--disable-asm \
	&& touch $(BUILD_LIB_DIR)/libass/configured

$(DIST_DIR)/lib/libass.a: $(LIBASS_SRC) $(BUILD_LIB_DIR)/libass/configured $(DIST_DIR)/lib/libharfbuzz.a $(DIST_DIR)/lib/libfribidi.a $(DIST_DIR)/lib/libfreetype.a $(DIST_DIR)/lib/libbrotlidec.a
	cd $(BUILD_LIB_DIR)/libass && $(JASSUB_MAKE) install

LIBASS_DEPS = \
	$(DIST_DIR)/lib/libfribidi.a \
	$(DIST_DIR)/lib/libbrotlicommon.a \
	$(DIST_DIR)/lib/libbrotlidec.a \
	$(DIST_DIR)/lib/libfreetype.a \
	$(DIST_DIR)/lib/libharfbuzz.a \
	$(DIST_DIR)/lib/libass.a


dist: $(LIBASS_DEPS) src/wasm/$(WORKER_NAME).js

# Dist Files https://github.com/emscripten-core/emscripten/blob/main/src/settings.js

# args for increasing performance
# https://github.com/emscripten-core/emscripten/issues/13899
PERFORMANCE_ARGS = \
		-s BINARYEN_EXTRA_PASSES=--one-caller-inline-max-function-size=19306 \
		-s INVOKE_RUN=0 \
		-s DISABLE_EXCEPTION_CATCHING=1 \
		-s TEXTDECODER=2 \
		-s INITIAL_MEMORY=32MB \
		-s DYNAMIC_EXECUTION=0 \
		-s MINIMAL_RUNTIME_STREAMING_WASM_INSTANTIATION=1 \
		-flto \
		-fno-exceptions \
		-fno-math-errno \
		-mnontrapping-fptoint \
		-msign-ext \
		-mreference-types \
		-s STACK_SIZE=256KB \
		-ffast-math \
		-matomics \
		-O3

# args for reducing size
SIZE_ARGS = \
		-fno-rtti \
		-DEMSCRIPTEN_HAS_UNBOUND_TYPE_NAMES=0 \
		-s POLYFILL=0 \
		-s FILESYSTEM=0 \
		-s AUTO_JS_LIBRARIES=0 \
		-s AUTO_NATIVE_LIBRARIES=0 \
		-s HTML5_SUPPORT_DEFERRING_USER_SENSITIVE_REQUESTS=0 \
		-s INCOMING_MODULE_JS_API="[]" \
		-s USE_SDL=0 \
		-s EXPORTED_RUNTIME_METHODS="[]" \
		-s MINIMAL_RUNTIME=1 

# emmalloc, which mimalloc also gets its memory from, returns memory past the end of the heap if address + size exceeds 4 GB
# libass allocates less than 2 GB at once, so this can not happen with a maximum of 2 GB
MEMORY_ARGS = \
		-s MAXIMUM_MEMORY=2GB \
		-s MEMORY_GROWTH_LINEAR_STEP=4MB

# args that are required for this to even work at all
# emsdk 7 targets Chrome 93 by default and uses Object.hasOwn, which Chrome 85 does not have
COMPAT_ARGS = \
		-s MIN_CHROME_VERSION=85 \
		-s WASM=1 \
		-s EXPORTED_FUNCTIONS="['_malloc']" \
		-s EXPORT_KEEPALIVE=1 \
		-s DISABLE_EXCEPTION_THROWING=1 \
		-s DEFAULT_LIBRARY_FUNCS_TO_INCLUDE='["$$stringToNewUTF8"]' \
		-mbulk-memory

# turns out GROWABLE_ARRAYBUFFERS are just insanely not worth it, 0 perf gain, but a bunch of compat issues
src/wasm/$(WORKER_NAME).js: src/JASSUB.cpp src/worker/pre-worker.js src/worker/extern-pre-worker.js $(LIBASS_DEPS)
	mkdir -p src/wasm
	em++ src/JASSUB.cpp $(LIBASS_DEPS) \
		$(WORKER_ARGS) \
		$(PERFORMANCE_ARGS) \
		$(SIZE_ARGS) \
		$(COMPAT_ARGS) \
		--extern-pre-js src/worker/extern-pre-worker.js \
		--pre-js src/worker/pre-worker.js \
		--emit-tsd='types.d.ts' \
		-s ENVIRONMENT=web,worker \
		-s EXIT_RUNTIME=0 \
		-s ALLOW_MEMORY_GROWTH=1 \
		$(MEMORY_ARGS) \
		-s GROWABLE_ARRAYBUFFERS=0  \
		-s MODULARIZE=1 \
		-s EXPORT_ES6=1 \
		-lembind \
		-pthread \
		-s PTHREAD_POOL_SIZE='(moduleArg.__poolSize|0)' \
		-o $@

# dist/license/all:
#	@#FIXME: allow -j in toplevel Makefile and reintegrate licence extraction into this file
#	make -j "$$(nproc)" -f Makefile_licence all

# dist/js/COPYRIGHT: dist/license/all
#	cp "$<" "$@"

# Clean Tasks

clean: clean-dist clean-libs clean-jassub

clean-dist:
	rm -frv dist/libraries/*
	rm -frv src/wasm/*
	rm -frv dist/license/*
clean-libs:
	rm -frv dist/libraries build/lib
clean-jassub:
	cd src && git clean -fdX

git-checkout:
	git submodule sync --recursive && \
	git submodule update --init --recursive

SUBMODULES := brotli freetype fribidi harfbuzz libass
git-smreset: $(addprefix git-, $(SUBMODULES))

$(foreach subm, $(SUBMODULES), $(eval $(call TR_GIT_SM_RESET,$(subm))))

server: # Node http server npm i -g http-server
	http-server

.PHONY: clean clean-dist clean-libs clean-jassub git-checkout git-smreset server
