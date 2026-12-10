CC               ?= gcc
CC_ANDROID_ARM64 ?= zig cc -target aarch64-linux-musl
CC_ANDROID_ARMV7 ?= zig cc -target arm-linux-musleabihf
CC_ANDROID_X64   ?= zig cc -target x86_64-linux-musl
CC_ANDROID_X86   ?= zig cc -target x86-linux-musl
CC_WIN64         ?= zig cc -target x86_64-windows-gnu
CC_WIN32         ?= zig cc -target x86-windows-gnu
CC_MACOS_ARM64   ?= zig cc -target aarch64-macos
CC_MACOS_X64     ?= zig cc -target x86_64-macos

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
LDFLAGS      := -pthread -lm

SRCS    := src/bitboard.c src/tables.c src/tt.c src/endgame.c src/syzygy.c src/board.c src/eval.c src/movegen.c src/search.c src/book.c src/uci.c
HDRS    := src/knightstalker.h src/compat.h src/bitboard.h src/tables.h src/tt.h src/endgame.h src/syzygy.h src/fathom/tbprobe.h src/fathom/tbconfig.h
TB_SRC  := src/fathom/tbprobe.c
TB_DEPS := src/fathom/tbprobe.c src/fathom/tbchess.c src/fathom/tbprobe.h src/fathom/tbconfig.h src/fathom/stdendian.h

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
	$(CC_ANDROID_ARM64) $(TB_CFLAGS) -flto -fPIE -c $(TB_SRC) -o $@

$(BUILD_DIR)/tb_android_armv7.o: $(TB_DEPS) | $(BUILD_DIR)
	$(CC_ANDROID_ARMV7) $(TB_CFLAGS) -fPIE -c $(TB_SRC) -o $@

$(BUILD_DIR)/tb_android_x64.o: $(TB_DEPS) | $(BUILD_DIR)
	$(CC_ANDROID_X64) $(TB_CFLAGS) -flto -fPIE -c $(TB_SRC) -o $@

$(BUILD_DIR)/tb_android_x86.o: $(TB_DEPS) | $(BUILD_DIR)
	$(CC_ANDROID_X86) $(TB_CFLAGS) -flto -fPIE -c $(TB_SRC) -o $@

$(BIN64): $(SRCS) $(HDRS) $(BUILD_DIR)/tb_x64.o
	$(CC) -m64 $(STD) $(WARN) $(OPT64) -o $@ $(SRCS) $(BUILD_DIR)/tb_x64.o $(LDFLAGS)

$(BIN32): $(SRCS) $(HDRS) $(BUILD_DIR)/tb_x86.o
	$(CC) -m32 $(STD) $(WARN) $(OPT32) -o $@ $(SRCS) $(BUILD_DIR)/tb_x86.o $(LDFLAGS)

$(BIN_ASAN): $(SRCS) $(HDRS) $(BUILD_DIR)/tb_asan.o
	$(CC) -m64 $(STD) $(WARN) -O2 -g -fsanitize=address,undefined -fno-omit-frame-pointer -o $@ $(SRCS) $(BUILD_DIR)/tb_asan.o $(LDFLAGS)

pgo: $(SRCS) $(HDRS) $(BUILD_DIR)/tb_x64.o
	$(CC) -m64 $(STD) $(WARN) $(OPT64) -fprofile-generate=pgo_prof -o $(BIN64) $(SRCS) $(BUILD_DIR)/tb_x64.o $(LDFLAGS)
	./$(BIN64) --bench 13 1
	$(CC) -m64 $(STD) $(WARN) $(OPT64) -fprofile-use=pgo_prof -fprofile-correction -o $(BIN64) $(SRCS) $(BUILD_DIR)/tb_x64.o $(LDFLAGS)
	rm -rf pgo_prof

$(WIN64): $(SRCS) $(HDRS) $(BUILD_DIR)/tb_win64.o
	$(CC_WIN64) $(WFLAGS) -o $@ $(SRCS) $(BUILD_DIR)/tb_win64.o -lm

$(WIN32): $(SRCS) $(HDRS) $(BUILD_DIR)/tb_win32.o
	$(CC_WIN32) $(WFLAGS) -o $@ $(SRCS) $(BUILD_DIR)/tb_win32.o -lm

$(MACOS_ARM64): $(SRCS) $(HDRS) $(BUILD_DIR)/tb_macos_arm64.o
	$(CC_MACOS_ARM64) $(MFLAGS) -o $@ $(SRCS) $(BUILD_DIR)/tb_macos_arm64.o -lm

$(MACOS_X64): $(SRCS) $(HDRS) $(BUILD_DIR)/tb_macos_x64.o
	$(CC_MACOS_X64) $(MFLAGS) -o $@ $(SRCS) $(BUILD_DIR)/tb_macos_x64.o -lm

$(ANDROID_ARM64): $(SRCS) $(HDRS) $(BUILD_DIR)/tb_android_arm64.o
	$(CC_ANDROID_ARM64) $(AFLAGS) -o $@ $(SRCS) $(BUILD_DIR)/tb_android_arm64.o -lm

$(ANDROID_ARMV7): $(SRCS) $(HDRS) $(BUILD_DIR)/tb_android_armv7.o
	$(CC_ANDROID_ARMV7) $(AFLAGS_ARMV7) -o $@ $(SRCS) $(BUILD_DIR)/tb_android_armv7.o -lm

$(ANDROID_X64): $(SRCS) $(HDRS) $(BUILD_DIR)/tb_android_x64.o
	$(CC_ANDROID_X64) $(AFLAGS) -o $@ $(SRCS) $(BUILD_DIR)/tb_android_x64.o -lm

$(ANDROID_X86): $(SRCS) $(HDRS) $(BUILD_DIR)/tb_android_x86.o
	$(CC_ANDROID_X86) $(AFLAGS) -o $@ $(SRCS) $(BUILD_DIR)/tb_android_x86.o -lm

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
