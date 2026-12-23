# Host tests for the Dhara RT-Thread port.
#
# Builds the port against the minimal RT-Thread shim in shim/ and runs
# functional tests for both backends.  This does not replace building
# inside a real RT-Thread tree / on real NAND; it catches API misuse,
# geometry/RMW/resume bugs and backend contract violations early.
#
#   make -C tests/rtthread test

CC ?= cc
# -Wno-sign-compare/-Wno-unused-parameter: pre-existing warnings in the
# upstream Dhara core/ECC sources, not in the port.
CFLAGS ?= -O1 -g -Wall -Wextra -Werror -Wno-sign-compare \
	-Wno-unused-parameter -std=gnu11
CPPFLAGS += -Ishim -I../../include -I../../port/rtthread/include -I../../ecc

CORE = ../../dhara/error.c ../../dhara/journal.c ../../dhara/map.c
BLK = ../../port/rtthread/dhara_rtt_blk.c
ECC = ../../ecc/bch.c ../../ecc/gf13.c ../../ecc/hamming.c ../../ecc/crc32.c

COMMON_DEFS = -DPKG_USING_DHARA -DPKG_DHARA_SECTOR_SIZE=512 \
	-DPKG_DHARA_GC_RATIO=4

RAM_DEFS = $(COMMON_DEFS) -DPKG_DHARA_USING_RAM_NAND \
	-DPKG_DHARA_RAM_LOG2_PAGE_SIZE=11 \
	-DPKG_DHARA_RAM_LOG2_PAGES_PER_BLOCK=6 \
	-DPKG_DHARA_RAM_NUM_BLOCKS=64 \
	-DPKG_DHARA_USING_SAMPLE -DRT_USING_FINSH

MTD_DEFS = $(COMMON_DEFS) -DPKG_DHARA_USING_MTD_NAND -DRT_USING_MTD_NAND

all: test_ram test_mtd test_mtd_move

test_ram: test_ram.c shim.c $(CORE) $(BLK) \
		../../port/rtthread/dhara_rtt_ram.c \
		../../examples/dhara_rtt_sample.c $(ECC)
	$(CC) $(CFLAGS) $(CPPFLAGS) $(RAM_DEFS) -o $@ $^

test_mtd: test_mtd.c shim.c $(CORE) $(BLK) \
		../../port/rtthread/dhara_rtt_mtd.c
	$(CC) $(CFLAGS) $(CPPFLAGS) $(MTD_DEFS) -o $@ $^

test_mtd_move: test_mtd.c shim.c $(CORE) $(BLK) \
		../../port/rtthread/dhara_rtt_mtd.c
	$(CC) $(CFLAGS) $(CPPFLAGS) $(MTD_DEFS) -DTEST_MOVE_PAGE -o $@ $^

# The block device must also compile against the legacy (pre-device-ops)
# rt_device layout.
legacy_ops_check:
	$(CC) $(CFLAGS) $(CPPFLAGS) $(RAM_DEFS) -DDHARA_TEST_LEGACY_OPS \
		-c -o /dev/null $(BLK)
	$(CC) $(CFLAGS) $(CPPFLAGS) $(RAM_DEFS) -DDHARA_TEST_LEGACY_OPS \
		-c -o /dev/null shim.c
	$(CC) $(CFLAGS) $(CPPFLAGS) $(RAM_DEFS) -DPKG_DHARA_SYNC_ON_WRITE \
		-c -o /dev/null $(BLK)

# SConscript source selection for every backend/ECC/sample combination,
# without needing SCons or an RT-Thread tree.
sconscript_check:
	python3 check_sconscript.py

test: all legacy_ops_check sconscript_check
	./test_ram
	./test_mtd
	./test_mtd_move

clean:
	rm -f test_ram test_mtd test_mtd_move

.PHONY: all test clean legacy_ops_check sconscript_check
