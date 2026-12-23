# Dhara for RT-Thread

[Dhara](README) is a small NAND flash translation layer for
resource-constrained systems: perfect wear-levelling, trim, bad-block
handling, atomic sector writes with power-fail rollback to the last
sync point, and O(log n) worst-case operations including startup.

This port packages Dhara for [RT-Thread](https://www.rt-thread.org/)
5.x and exposes the FTL as a standard RT-Thread **block device**, so
DFS/FatFs (or any other block consumer) can mount it directly.

```
DFS / FatFs
    │  512-byte logical sectors (configurable)
RT-Thread block device          port/rtthread/dhara_rtt_blk.c
    │  dhara_map_*()
Dhara map + journal             dhara/map.c, dhara/journal.c
    │  dhara_nand_*()
NAND backend (exactly one)
    ├─ RT-Thread MTD NAND       port/rtthread/dhara_rtt_mtd.c
    ├─ RAM simulated NAND       port/rtthread/dhara_rtt_ram.c
    └─ your own dhara_nand_*()  (custom backend)
```

## Quick start

### As an RT-Thread package

Enable it in `menuconfig`:

```
RT-Thread online packages
  system packages
    [*] Dhara NAND flash translation layer
        Dhara NAND backend (RT-Thread MTD NAND device)  --->
        (512) Logical sector size presented to DFS/FatFs
        (4)   Default garbage-collection ratio
        (5)   Bad-block allowance for the presented capacity (percent)
```

then `pkgs --update` and build as usual. The package index entry is
not part of this repository; until it is published, copy this tree to
`packages/system/dhara-rtt` in your BSP (or add it as a local package)
so that its `Kconfig`/`SConscript` are picked up.

### Manual integration

Add `dhara/*.c`, `port/rtthread/dhara_rtt_blk.c` and one backend to
your build, put `include/` and `port/rtthread/include/` on the include
path, and define the configuration macros yourself, e.g.:

```c
#define PKG_USING_DHARA
#define PKG_DHARA_USING_MTD_NAND
#define PKG_DHARA_SECTOR_SIZE   512
#define PKG_DHARA_GC_RATIO      4
```

## Usage

### On an MTD NAND device

The board driver registers its NAND chip with
`rt_mtd_nand_register_device()` as usual; then:

```c
#include "dhara_rtt.h"

static struct dhara_rtt_device dhara_dev;

int mount_nand(void)
{
    rt_err_t result = dhara_rtt_mtd_register(&dhara_dev, "dhara0",
                                             "nand0", PKG_DHARA_GC_RATIO);
    if (result != RT_EOK)
        return result;

    /* First use on a blank chip: create a filesystem once. */
    /* dfs_mkfs("elm", "dhara0"); */

    return dfs_mount("dhara0", "/nand", "elm", 0, NULL);
}
```

To give Dhara only part of a chip (for example, keep the first blocks
for a bootloader), use `dhara_rtt_mtd_register_range()` with an
absolute start block and block count. Blocks outside the range are
never read, erased or programmed.

### On the RAM simulated NAND (bring-up / testing)

Select the RAM backend in menuconfig, enable the sample, and run
`dhara_ram_test` in MSH. Or from code:

```c
static struct dhara_rtt_device dhara_dev;

dhara_rtt_ram_erase_all();              /* blank simulated chip */
dhara_rtt_ram_register(&dhara_dev, "dhara0", PKG_DHARA_GC_RATIO);
```

The simulated chip survives unregister/register, so resume behaviour
can be exercised without hardware.

### Custom backend

Select the custom backend, implement the seven `dhara_nand_*()`
functions declared in `include/dhara/nand.h` for your chip (the
bundled Hamming/BCH/CRC32 helpers in `ecc/` can be enabled for
software ECC), and register:

```c
static const struct dhara_nand my_nand = {
    .log2_page_size = 11,       /* 2048-byte pages */
    .log2_ppb       = 6,        /* 64 pages per eraseblock */
    .num_blocks     = 1024,
};
static struct dhara_rtt_device dhara_dev;

dhara_rtt_blk_register(&dhara_dev, "dhara0", &my_nand, 4);
```

### Lifecycle

* The caller owns the `struct dhara_rtt_device` (usually static) and
  must keep it alive until `dhara_rtt_blk_unregister()` returns.
  Buffers, the lock and the backend context are allocated and freed
  by the port.
* Registration resumes existing Dhara state if present. A blank chip
  starts as an empty map and logs a warning; an unreadable journal
  looks the same, so treat that warning seriously on a chip that
  should contain data.
* `dhara_rtt_blk_unregister()` syncs first and refuses to run while
  the device is still open (`-RT_EBUSY`).
* `dhara_rtt_format()` trims every sector and syncs. It destroys all
  data on the logical device.
* Always initialise the same chip with the same GC ratio.

## Configuration

| Option | Default | Meaning |
| --- | --- | --- |
| `PKG_DHARA_USING_MTD_NAND` / `_RAM_NAND` / `_CUSTOM_NAND` | MTD | NAND backend; exactly one is linked, because the Dhara core calls the global `dhara_nand_*()` functions |
| `PKG_DHARA_SECTOR_SIZE` | 512 | Logical sector size; power of two, must divide the page size |
| `PKG_DHARA_GC_RATIO` | 4 | GC steps per write; smaller = faster/more predictable, less capacity |
| `PKG_DHARA_BAD_BLOCK_ALLOWANCE_PERCENT` | 5 | See “Capacity” below |
| `PKG_DHARA_SYNC_ON_WRITE` | off | Sync after every block write (durable, slow, more wear) |
| `PKG_DHARA_USING_ECC` | off | Build `ecc/` helpers for a custom software-ECC backend |
| `PKG_DHARA_RAM_*` | 512 B × 32 × 128 | Simulated NAND geometry (2 MiB of heap) |
| `PKG_DHARA_USING_SAMPLE` | off | MSH commands (needs finsh) |

## Behaviour notes

**Sector size vs page size.** Dhara's unit is one NAND page. When the
logical sector is smaller (512 B sectors on a 2048 B page, the usual
FatFs setup), partial-page writes are read-modify-write of the whole
page, and reads fetch the whole page. Unmapped sectors read as
`0xff`. `RT_DEVICE_CTRL_BLK_ERASE` trims whole pages and
read-modify-writes partial ones, so neighbours outside the erased
range are preserved. The erase command takes a
`struct rt_device_blk_sectors` with an inclusive `sector_end`
(RT-Thread has no single convention for this command's argument, so
callers must use this form with Dhara devices).

**Durability.** Writes are atomic at Dhara sync points. Sync happens
on `RT_DEVICE_CTRL_BLK_SYNC`, on last device close, and on
unregister — the points DFS/FatFs already use. Enable
`PKG_DHARA_SYNC_ON_WRITE` only if every write must be durable on
return.

**Capacity.** Dhara's own capacity estimate shrinks as bad blocks are
discovered, but a filesystem must never see its device shrink. The
presented sector count is therefore computed once from a fixed
bad-block allowance (`PKG_DHARA_BAD_BLOCK_ALLOWANCE_PERCENT`, default
5 % — check your NAND datasheet's maximum initial bad-block count).
If the chip degrades beyond the allowance, writes near the end can
fail with a full-map error and a warning is logged at registration.

**Thread safety.** Every map operation is serialised with a mutex;
the block device can be used from multiple threads. The NAND backend
scratch buffers rely on that serialisation.

**Geometry reported.** `bytes_per_sector` is the configured sector
size, `sector_count` the stable capacity above, and `block_size` one
Dhara page (the smallest independently trimmable unit), not the
physical eraseblock. `RT_DEVICE_CTRL_BLK_PARTITION` is not
implemented; partition inside the filesystem or with
`dhara_rtt_mtd_register_range()`.

## MTD NAND backend contract

The adapter is only as correct as the MTD driver under it. It relies
on the following, which the board driver must provide:

* `page_size` and `pages_per_block` are powers of two; page size at
  least 256 bytes.
* `read_page`/`write_page` are called with `data_len == page_size`
  and `spare == RT_NULL, spare_len == 0`. The driver owns ECC and OOB
  layout entirely: programming must store ECC, reading must correct
  what it can and report the rest. Dhara consumes no OOB bytes.
* `read_page` returns `RT_EOK`, `RT_MTD_EECC_CORRECT` (corrected —
  treated as success), or an error such as `RT_MTD_EECC`
  (uncorrectable — reported to Dhara as an ECC error). Reads are
  always full-page so ECC coverage is complete even for partial
  logical reads. A fully erased page may report an ECC error; the
  adapter checks the content and still treats all-`0xff` as free.
* `write_page`/`erase_block` return `RT_EOK` only when the chip
  status confirms success; any error is reported to Dhara as a bad
  block, which then relocates and marks it.
* `check_block` returns `RT_EOK` for a good block and an error for a
  bad one (the convention used by RT-Thread MTD NAND drivers). It is
  optional: without it (`-RT_ENOSYS`) factory bad blocks are found
  through erase/program failures instead. `mark_badblock` is likewise
  optional but strongly recommended, so worn-out blocks stay marked
  across resets.
* `move_page` is optional. When present it must preserve ECC
  correctness (internal copy with ECC, or read-correct-reprogram);
  when absent the adapter copies through a RAM page buffer.
* Partial-page programming is not exploited: Dhara pages are whole
  NAND pages. (A custom backend can subdivide pages if the chip
  supports partial programming with complete ECC per sub-page.)

## Sample commands

With `PKG_DHARA_USING_SAMPLE` and finsh:

```
dhara_ram_test              self-test on the simulated NAND (RAM backend)
dhara_mtd_init dhara0 nand0 register dhara0 on MTD device nand0
dhara_info dhara0           print geometry
dhara_format dhara0 yes     erase the whole logical device
```

## Host tests

`tests/rtthread/` builds the port against a minimal RT-Thread shim
and runs functional tests for both backends (geometry, partial-page
read-modify-write, erase ranges, resume, format, GC stress, factory
bad blocks, ECC result mapping, partition isolation, `move_page`
present/absent), plus SConscript source-selection checks for every
backend combination:

```
make -C tests/rtthread test
make test        # upstream Dhara host tests
```

Host tests do not replace building inside a real RT-Thread tree and
validating on real NAND with the target board's MTD driver — in
particular the ECC/OOB behaviour and bad-block marking of that driver
must be verified on hardware before trusting data to it.

## License

Dhara is distributed under the permissive license in [LICENSE](LICENSE)
(ISC-style). The RT-Thread port files carry the same terms.
