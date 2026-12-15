CC               ?= gcc
CXX              ?= g++
AR               ?= ar
CC_ANDROID_ARM64 ?= zig cc -target aarch64-linux-musl
CC_ANDROID_ARMV7 ?= zig cc -target arm-linux-musleabihf
CC_ANDROID_X64   ?= zig cc -target x86_64-linux-musl
CC_ANDROID_X86   ?= zig cc -target x86-linux-musl
CC_WIN64         ?= zig cc -target x86_64-windows-gnu
CC_WIN32         ?= zig cc -target x86-windows-gnu
CC_MACOS_ARM64   ?= zig cc -target aarch64-macos
CC_MACOS_X64     ?= zig cc -target x86_64-macos

CXX_ANDROID_ARM64 ?= zig c++ -target aarch64-linux-musl
CXX_ANDROID_ARMV7 ?= zig c++ -target arm-linux-musleabihf
CXX_ANDROID_X64   ?= zig c++ -target x86_64-linux-musl
CXX_ANDROID_X86   ?= zig c++ -target x86-linux-musl
CXX_WIN64         ?= zig c++ -target x86_64-windows-gnu
CXX_WIN32         ?= zig c++ -target x86-windows-gnu
CXX_MACOS_ARM64   ?= zig c++ -target aarch64-macos
CXX_MACOS_X64     ?= zig c++ -target x86_64-macos

WITH_FELICITY ?= 1

STD     := -std=c23
WARN    := -Wall -Wextra -Werror -Wpedantic
ARCH    ?=
ifeq ($(NATIVE),1)
ARCH    := -march=native
endif
OPT64        := -O3 -flto=auto -fno-plt $(ARCH)
OPT32        := -O3 -flto=auto -fno-plt -fomit-frame-pointer $(ARCH)
AFLAGS       := $(STD) $(WARN) -O3 -flto -pthread -static -fPIE -pie -s
AFLAGS_ARMV7 := $(STD) $(WARN) -O3 -pthread -static -fPIE -pie -s
WFLAGS       := $(STD) $(WARN) -O3 -s
MFLAGS       := $(STD) $(WARN) -O3 -pthread
TB_CFLAGS    := -std=c11 -D_POSIX_C_SOURCE=200809L -O3 -Wno-unused-function -Wno-sign-compare -Wno-unused-parameter -Wno-implicit-fallthrough
TB_WFLAGS    := -std=c11 -O3 -Wno-unused-function -Wno-sign-compare -Wno-unused-parameter -Wno-implicit-fallthrough
FE_CXXFLAGS  := -std=c++20 -O3 -D_CHESS_ -D_FELICITY_CHESS_ -D_7ZIP_ST -Isrc/felicity_upstream -Isrc -Wno-unused-parameter -Wno-sign-compare -Wno-unused-variable -Wno-missing-field-initializers
FE_LZMAFLAGS := -std=c11 -O3 -D_7ZIP_ST -w
LDFLAGS      := -pthread -lm

SRCS    := src/bitboard.c src/tables.c src/tt.c src/endgame.c src/syzygy.c src/board.c src/eval.c src/movegen.c src/search.c src/book.c src/uci.c
HDRS    := src/knightstalker.h src/compat.h src/bitboard.h src/tables.h src/tt.h src/endgame.h src/eval_params.h src/gambit_book.h src/syzygy.h src/felicity.h src/fathom/tbprobe.h src/fathom/tbconfig.h
TB_SRC  := src/fathom/tbprobe.c
TB_DEPS := src/fathom/tbprobe.c src/fathom/tbchess.c src/fathom/tbprobe.h src/fathom/tbconfig.h src/fathom/stdendian.h

FE_CXX_SRCS := \
	src/felicity_bridge.cpp \
	src/felicity_upstream/base/base.cpp \
	src/felicity_upstream/base/comm.cpp \
	src/felicity_upstream/base/fileutil.cpp \
	src/felicity_upstream/base/strutil.cpp \
	src/felicity_upstream/chess/chess.cpp \
	src/felicity_upstream/fegtb/fegtb.cpp \
	src/felicity_upstream/fegtb/fegtbchecksum.cpp \
	src/felicity_upstream/fegtb/fegtbdb.cpp \
	src/felicity_upstream/fegtb/fegtbfile.cpp \
	src/felicity_upstream/fegtb/fegtbfile_cs.cpp \
	src/felicity_upstream/fegtb/fegtbkey.cpp \
	src/felicity_upstream/fegtb/fegtbkey_cs.cpp
FE_LZMA_SRC := src/felicity_upstream/3rdparty/lzma/LzmaDec.c

BUILD_DIR := build

BIN64          := knightstalker2026-x86_64
BIN32          := knightstalker2026-x86
BIN_ASAN       := knightstalker2026-asan
WIN64          := knightstalker2026-win64.exe
WIN32          := knightstalker2026-win32.exe
MACOS_ARM64    := knightstalker2026-macos-arm64
MACOS_X64      := knightstalker2026-macos-x86_64
ANDROID_ARM64  := knightstalker2026-android-arm64
ANDROID_ARMV7  := knightstalker2026-android-armv7
ANDROID_X64    := knightstalker2026-android-x86_64
ANDROID_X86    := knightstalker2026-android-x86
ANDROID_OEX    := knightstalker2026-android-oex.apk

OEX_DEPS := tools/build_oex_apk.sh \
            android-oex/app/src/main/AndroidManifest.xml \
            android-oex/app/src/main/res/xml/enginelist.xml \
            android-oex/app/src/main/java/com/knightstalker2026/uci/KnightStalkerProvider.java \
            android-oex/app/src/main/java/com/knightstalker2026/uci/MainActivity.java

ifeq ($(WITH_FELICITY),1)
define FE_ARCHIVE_RULES
$(BUILD_DIR)/fe_$(1).a: $(FE_CXX_SRCS) $(FE_LZMA_SRC) src/felicity.h | $(BUILD_DIR)
	mkdir -p $(BUILD_DIR)/fe_$(1)
	$(3) $(4) $(FE_LZMAFLAGS) -c $(FE_LZMA_SRC) -o $(BUILD_DIR)/fe_$(1)/LzmaDec.o
	for f in $(FE_CXX_SRCS); do \
		base=$$$$(basename $$$$f .cpp); \
		$(2) $(4) $(FE_CXXFLAGS) -c $$$$f -o $(BUILD_DIR)/fe_$(1)/$$$$base.o || exit 1; \
	done
	$(5) rcs $$@ $(BUILD_DIR)/fe_$(1)/*.o
endef

ASAN_FLAGS := -m64 -O2 -g -fsanitize=address,undefined -fno-omit-frame-pointer

$(eval $(call FE_ARCHIVE_RULES,x64,$(CXX),$(CC),-m64 $(ARCH),$(AR)))
$(eval $(call FE_ARCHIVE_RULES,x86,$(CXX),$(CC),-m32 $(ARCH),$(AR)))
$(eval $(call FE_ARCHIVE_RULES,asan,$(CXX),$(CC),$(ASAN_FLAGS),$(AR)))
$(eval $(call FE_ARCHIVE_RULES,win64,$(CXX_WIN64),$(CC_WIN64),,zig ar))
$(eval $(call FE_ARCHIVE_RULES,win32,$(CXX_WIN32),$(CC_WIN32),,zig ar))
$(eval $(call FE_ARCHIVE_RULES,macos_arm64,$(CXX_MACOS_ARM64),$(CC_MACOS_ARM64),,zig ar))
$(eval $(call FE_ARCHIVE_RULES,macos_x64,$(CXX_MACOS_X64),$(CC_MACOS_X64),,zig ar))
$(eval $(call FE_ARCHIVE_RULES,android_arm64,$(CXX_ANDROID_ARM64),$(CC_ANDROID_ARM64),-fPIE,zig ar))
$(eval $(call FE_ARCHIVE_RULES,android_armv7,$(CXX_ANDROID_ARMV7),$(CC_ANDROID_ARMV7),-fPIE,zig ar))
$(eval $(call FE_ARCHIVE_RULES,android_x64,$(CXX_ANDROID_X64),$(CC_ANDROID_X64),-fPIE,zig ar))
$(eval $(call FE_ARCHIVE_RULES,android_x86,$(CXX_ANDROID_X86),$(CC_ANDROID_X86),-fPIE,zig ar))

FE_DEP_x64           := $(BUILD_DIR)/fe_x64.a
FE_DEP_x86           := $(BUILD_DIR)/fe_x86.a
FE_DEP_asan          := $(BUILD_DIR)/fe_asan.a
FE_DEP_win64         := $(BUILD_DIR)/fe_win64.a
FE_DEP_win32         := $(BUILD_DIR)/fe_win32.a
FE_DEP_macos_arm64   := $(BUILD_DIR)/fe_macos_arm64.a
FE_DEP_macos_x64     := $(BUILD_DIR)/fe_macos_x64.a
FE_DEP_android_arm64 := $(BUILD_DIR)/fe_android_arm64.a
FE_DEP_android_armv7 := $(BUILD_DIR)/fe_android_armv7.a
FE_DEP_android_x64   := $(BUILD_DIR)/fe_android_x64.a
FE_DEP_android_x86   := $(BUILD_DIR)/fe_android_x86.a

LINK_x64           := $(CXX) -m64
LINK_x86           := $(CXX) -m32
LINK_asan          := $(CXX) -m64
LINK_win64         := $(CXX_WIN64)
LINK_win32         := $(CXX_WIN32)
LINK_macos_arm64   := $(CXX_MACOS_ARM64)
LINK_macos_x64     := $(CXX_MACOS_X64)
LINK_android_arm64 := $(CXX_ANDROID_ARM64)
LINK_android_armv7 := $(CXX_ANDROID_ARMV7)
LINK_android_x64   := $(CXX_ANDROID_X64)
LINK_android_x86   := $(CXX_ANDROID_X86)
else
SRCS += src/felicity_stub.c
LINK_x64           := $(CC) -m64
LINK_x86           := $(CC) -m32
LINK_asan          := $(CC) -m64
LINK_win64         := $(CC_WIN64)
LINK_win32         := $(CC_WIN32)
LINK_macos_arm64   := $(CC_MACOS_ARM64)
LINK_macos_x64     := $(CC_MACOS_X64)
LINK_android_arm64 := $(CC_ANDROID_ARM64)
LINK_android_armv7 := $(CC_ANDROID_ARMV7)
LINK_android_x64   := $(CC_ANDROID_X64)
LINK_android_x86   := $(CC_ANDROID_X86)
endif

.PHONY: all 64 32 asan pgo windows macos android android-oex release-all test clean

all: 64 32

64: $(BIN64)

32: $(BIN32)

asan: $(BIN_ASAN)

windows: $(WIN64) $(WIN32)

macos: $(MACOS_ARM64) $(MACOS_X64)

android: $(ANDROID_ARM64) $(ANDROID_ARMV7) $(ANDROID_X64) $(ANDROID_X86)

android-oex: $(ANDROID_OEX)

release-all: all windows macos android-oex

$(BUILD_DIR):
	mkdir -p $(BUILD_DIR)

define CORE_OBJS_RULES
$(BUILD_DIR)/core_$(1).a: $(SRCS) $(HDRS) | $(BUILD_DIR)
	mkdir -p $(BUILD_DIR)/core_$(1)
	for f in $(SRCS); do \
		base=$$$$(basename $$$$f .c); \
		$(2) $(3) -c $$$$f -o $(BUILD_DIR)/core_$(1)/$$$$base.o || exit 1; \
	done
	$(4) rcs $$@ $(BUILD_DIR)/core_$(1)/*.o
endef

$(eval $(call CORE_OBJS_RULES,x64,$(CC),-m64 $(STD) $(WARN) $(OPT64),$(AR)))
$(eval $(call CORE_OBJS_RULES,x86,$(CC),-m32 $(STD) $(WARN) $(OPT32),$(AR)))
$(eval $(call CORE_OBJS_RULES,asan,$(CC),$(STD) $(WARN) $(ASAN_FLAGS),$(AR)))
$(eval $(call CORE_OBJS_RULES,win64,$(CC_WIN64),$(STD) $(WARN) -O3,zig ar))
$(eval $(call CORE_OBJS_RULES,win32,$(CC_WIN32),$(STD) $(WARN) -O3,zig ar))
$(eval $(call CORE_OBJS_RULES,macos_arm64,$(CC_MACOS_ARM64),$(STD) $(WARN) -O3 -pthread,zig ar))
$(eval $(call CORE_OBJS_RULES,macos_x64,$(CC_MACOS_X64),$(STD) $(WARN) -O3 -pthread,zig ar))
$(eval $(call CORE_OBJS_RULES,android_arm64,$(CC_ANDROID_ARM64),$(STD) $(WARN) -O3 -pthread -fPIE,zig ar))
$(eval $(call CORE_OBJS_RULES,android_armv7,$(CC_ANDROID_ARMV7),$(STD) $(WARN) -O3 -pthread -fPIE,zig ar))
$(eval $(call CORE_OBJS_RULES,android_x64,$(CC_ANDROID_X64),$(STD) $(WARN) -O3 -pthread -fPIE,zig ar))
$(eval $(call CORE_OBJS_RULES,android_x86,$(CC_ANDROID_X86),$(STD) $(WARN) -O3 -pthread -fPIE,zig ar))

$(BUILD_DIR)/tb_x64.o: $(TB_DEPS) | $(BUILD_DIR)
	$(CC) -m64 $(TB_CFLAGS) -flto=auto -fno-plt $(ARCH) -c $(TB_SRC) -o $@

$(BUILD_DIR)/tb_x86.o: $(TB_DEPS) | $(BUILD_DIR)
	$(CC) -m32 $(TB_CFLAGS) -flto=auto -fno-plt -fomit-frame-pointer $(ARCH) -c $(TB_SRC) -o $@

$(BUILD_DIR)/tb_asan.o: $(TB_DEPS) | $(BUILD_DIR)
	$(CC) -m64 $(TB_CFLAGS) -O2 -g -fsanitize=address,undefined -fno-omit-frame-pointer -c $(TB_SRC) -o $@

$(BUILD_DIR)/tb_win64.o: $(TB_DEPS) | $(BUILD_DIR)
	$(CC_WIN64) $(TB_WFLAGS) -c $(TB_SRC) -o $@

$(BUILD_DIR)/tb_win32.o: $(TB_DEPS) | $(BUILD_DIR)
	$(CC_WIN32) $(TB_WFLAGS) -c $(TB_SRC) -o $@

$(BUILD_DIR)/tb_macos_arm64.o: $(TB_DEPS) | $(BUILD_DIR)
	$(CC_MACOS_ARM64) $(TB_CFLAGS) -c $(TB_SRC) -o $@

$(BUILD_DIR)/tb_macos_x64.o: $(TB_DEPS) | $(BUILD_DIR)
	$(CC_MACOS_X64) $(TB_CFLAGS) -c $(TB_SRC) -o $@

$(BUILD_DIR)/tb_android_arm64.o: $(TB_DEPS) | $(BUILD_DIR)
	$(CC_ANDROID_ARM64) $(TB_CFLAGS) -fPIE -c $(TB_SRC) -o $@

$(BUILD_DIR)/tb_android_armv7.o: $(TB_DEPS) | $(BUILD_DIR)
	$(CC_ANDROID_ARMV7) $(TB_CFLAGS) -fPIE -c $(TB_SRC) -o $@

$(BUILD_DIR)/tb_android_x64.o: $(TB_DEPS) | $(BUILD_DIR)
	$(CC_ANDROID_X64) $(TB_CFLAGS) -fPIE -c $(TB_SRC) -o $@

$(BUILD_DIR)/tb_android_x86.o: $(TB_DEPS) | $(BUILD_DIR)
	$(CC_ANDROID_X86) $(TB_CFLAGS) -fPIE -c $(TB_SRC) -o $@

$(BIN64): $(BUILD_DIR)/core_x64.a $(BUILD_DIR)/tb_x64.o $(FE_DEP_x64)
	$(LINK_x64) $(OPT64) -o $@ $(BUILD_DIR)/core_x64.a $(BUILD_DIR)/tb_x64.o $(FE_DEP_x64) $(LDFLAGS)

$(BIN32): $(BUILD_DIR)/core_x86.a $(BUILD_DIR)/tb_x86.o $(FE_DEP_x86)
	$(LINK_x86) $(OPT32) -o $@ $(BUILD_DIR)/core_x86.a $(BUILD_DIR)/tb_x86.o $(FE_DEP_x86) $(LDFLAGS)

$(BIN_ASAN): $(BUILD_DIR)/core_asan.a $(BUILD_DIR)/tb_asan.o $(FE_DEP_asan)
	$(LINK_asan) -O2 -g -fsanitize=address,undefined -fno-omit-frame-pointer -o $@ $(BUILD_DIR)/core_asan.a $(BUILD_DIR)/tb_asan.o $(FE_DEP_asan) $(LDFLAGS)

pgo: $(SRCS) $(HDRS) $(BUILD_DIR)/tb_x64.o $(FE_DEP_x64)
	mkdir -p $(BUILD_DIR)/pgo_gen
	for f in $(SRCS); do base=$$(basename $$f .c); $(CC) -m64 $(STD) $(WARN) $(OPT64) -fprofile-generate=pgo_prof -c $$f -o $(BUILD_DIR)/pgo_gen/$$base.o || exit 1; done
	$(LINK_x64) $(OPT64) -fprofile-generate=pgo_prof -o $(BIN64) $(BUILD_DIR)/pgo_gen/*.o $(BUILD_DIR)/tb_x64.o $(FE_DEP_x64) $(LDFLAGS)
	./$(BIN64) --bench 13 1
	mkdir -p $(BUILD_DIR)/pgo_use
	for f in $(SRCS); do base=$$(basename $$f .c); $(CC) -m64 $(STD) $(WARN) $(OPT64) -fprofile-use=pgo_prof -fprofile-correction -c $$f -o $(BUILD_DIR)/pgo_use/$$base.o || exit 1; done
	$(LINK_x64) $(OPT64) -fprofile-use=pgo_prof -fprofile-correction -o $(BIN64) $(BUILD_DIR)/pgo_use/*.o $(BUILD_DIR)/tb_x64.o $(FE_DEP_x64) $(LDFLAGS)
	rm -rf pgo_prof $(BUILD_DIR)/pgo_gen $(BUILD_DIR)/pgo_use

$(WIN64): $(BUILD_DIR)/core_win64.a $(BUILD_DIR)/tb_win64.o $(FE_DEP_win64)
	$(LINK_win64) -O3 -s -o $@ $(BUILD_DIR)/core_win64.a $(BUILD_DIR)/tb_win64.o $(FE_DEP_win64) -lm

$(WIN32): $(BUILD_DIR)/core_win32.a $(BUILD_DIR)/tb_win32.o $(FE_DEP_win32)
	$(LINK_win32) -O3 -s -o $@ $(BUILD_DIR)/core_win32.a $(BUILD_DIR)/tb_win32.o $(FE_DEP_win32) -lm

$(MACOS_ARM64): $(BUILD_DIR)/core_macos_arm64.a $(BUILD_DIR)/tb_macos_arm64.o $(FE_DEP_macos_arm64)
	$(LINK_macos_arm64) -O3 -pthread -o $@ $(BUILD_DIR)/core_macos_arm64.a $(BUILD_DIR)/tb_macos_arm64.o $(FE_DEP_macos_arm64) -lm

$(MACOS_X64): $(BUILD_DIR)/core_macos_x64.a $(BUILD_DIR)/tb_macos_x64.o $(FE_DEP_macos_x64)
	$(LINK_macos_x64) -O3 -pthread -o $@ $(BUILD_DIR)/core_macos_x64.a $(BUILD_DIR)/tb_macos_x64.o $(FE_DEP_macos_x64) -lm

$(ANDROID_ARM64): $(BUILD_DIR)/core_android_arm64.a $(BUILD_DIR)/tb_android_arm64.o $(FE_DEP_android_arm64)
	$(LINK_android_arm64) -O3 -pthread -static -fPIE -pie -s -o $@ $(BUILD_DIR)/core_android_arm64.a $(BUILD_DIR)/tb_android_arm64.o $(FE_DEP_android_arm64) -lm

$(ANDROID_ARMV7): $(BUILD_DIR)/core_android_armv7.a $(BUILD_DIR)/tb_android_armv7.o $(FE_DEP_android_armv7)
	$(LINK_android_armv7) -O3 -pthread -static -fPIE -pie -s -o $@ $(BUILD_DIR)/core_android_armv7.a $(BUILD_DIR)/tb_android_armv7.o $(FE_DEP_android_armv7) -lm

$(ANDROID_X64): $(BUILD_DIR)/core_android_x64.a $(BUILD_DIR)/tb_android_x64.o $(FE_DEP_android_x64)
	$(LINK_android_x64) -O3 -pthread -static -fPIE -pie -s -o $@ $(BUILD_DIR)/core_android_x64.a $(BUILD_DIR)/tb_android_x64.o $(FE_DEP_android_x64) -lm

$(ANDROID_X86): $(BUILD_DIR)/core_android_x86.a $(BUILD_DIR)/tb_android_x86.o $(FE_DEP_android_x86)
	$(LINK_android_x86) -O3 -pthread -static -fPIE -pie -s -o $@ $(BUILD_DIR)/core_android_x86.a $(BUILD_DIR)/tb_android_x86.o $(FE_DEP_android_x86) -lm

$(ANDROID_OEX): $(ANDROID_ARM64) $(ANDROID_ARMV7) $(ANDROID_X64) $(ANDROID_X86) $(OEX_DEPS)
	bash tools/build_oex_apk.sh $@

test: all
	./$(BIN64) --version
	./$(BIN32) --version
	./$(BIN64) --perft 5
	./$(BIN32) --perft 5
	./$(BIN64) --bench 13 1
	./$(BIN32) --bench 13 1

clean:
	rm -rf $(BUILD_DIR) pgo_prof $(BIN64) $(BIN32) $(BIN_ASAN) $(WIN64) $(WIN32) $(MACOS_ARM64) $(MACOS_X64) $(ANDROID_ARM64) $(ANDROID_ARMV7) $(ANDROID_X64) $(ANDROID_X86) $(ANDROID_OEX) $(ANDROID_OEX).idsig
