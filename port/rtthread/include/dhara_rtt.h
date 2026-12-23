/*
 * Dhara NAND flash translation layer: RT-Thread port
 *
 * Copyright (C) 2026 Lin (wosayttn)
 *
 * Permission to use, copy, modify, and/or distribute this software for any
 * purpose with or without fee is hereby granted, provided that the above
 * copyright notice and this permission notice appear in all copies.
 *
 * THE SOFTWARE IS PROVIDED "AS IS" AND THE AUTHOR DISCLAIMS ALL WARRANTIES
 * WITH REGARD TO THIS SOFTWARE INCLUDING ALL IMPLIED WARRANTIES OF
 * MERCHANTABILITY AND FITNESS. IN NO EVENT SHALL THE AUTHOR BE LIABLE FOR
 * ANY SPECIAL, DIRECT, INDIRECT, OR CONSEQUENTIAL DAMAGES OR ANY DAMAGES
 * WHATSOEVER RESULTING FROM LOSS OF USE, DATA OR PROFITS, WHETHER IN AN
 * ACTION OF CONTRACT, NEGLIGENCE OR OTHER TORTIOUS ACTION, ARISING OUT OF
 * OR IN CONNECTION WITH THE USE OR PERFORMANCE OF THIS SOFTWARE.
 */

#ifndef DHARA_RTT_H_
#define DHARA_RTT_H_

#include <rtthread.h>
#include <rtdevice.h>

#include "dhara/map.h"
#include "dhara/nand.h"

#ifdef __cplusplus
extern "C" {
#endif

/*
 * Configuration normally comes from Kconfig (see the Kconfig file in the
 * repository root) and reaches this header through rtconfig.h.  The
 * defaults below only apply to manual integrations that define
 * PKG_USING_DHARA without using menuconfig.
 */
#ifndef PKG_DHARA_SECTOR_SIZE
#define PKG_DHARA_SECTOR_SIZE           512
#endif

#ifndef PKG_DHARA_GC_RATIO
#define PKG_DHARA_GC_RATIO              4
#endif

#ifndef PKG_DHARA_BAD_BLOCK_ALLOWANCE_PERCENT
#define PKG_DHARA_BAD_BLOCK_ALLOWANCE_PERCENT   5
#endif

/*
 * A Dhara map exposed as an RT-Thread block device.
 *
 * The caller owns this structure (typically a static object) and must keep
 * it alive until dhara_rtt_blk_unregister() returns.  All other resources
 * (journal/page buffers, lock, backend context) are allocated by the
 * register functions and released by dhara_rtt_blk_unregister().
 *
 * The block device presents PKG_DHARA_SECTOR_SIZE-byte logical sectors.
 * When that is smaller than the NAND page, partial-page writes are done
 * as read-modify-write of the whole Dhara sector (one NAND page).
 */
struct dhara_rtt_device
{
    struct rt_device parent;

    struct dhara_map map;
    const struct dhara_nand *nand;

    rt_uint8_t *journal_buf;    /* page buffer owned by the journal */
    rt_uint8_t *page_buf;       /* scratch page for block read/write */
    rt_mutex_t lock;            /* serialises every map operation */

    rt_uint32_t page_size;
    rt_uint32_t sector_size;
    rt_uint32_t sectors_per_page;
    rt_uint64_t sector_count;   /* usable logical sectors */

    void *backend;              /* backend context, if any */
    void (*backend_free)(void *backend);
    rt_bool_t registered;
};

/*
 * Register a block device on top of a caller-provided Dhara NAND layer.
 * Use this with the "custom" backend, where the application implements
 * the dhara_nand_*() functions declared in dhara/nand.h.  The nand
 * structure must outlive the registration.
 *
 * On registration the existing Dhara state is resumed if present; a
 * blank (or unrecognisable) chip starts as an empty map, exactly as
 * dhara_map_resume() specifies.  gc_ratio is passed to dhara_map_init()
 * and must be the same every time the same chip is initialised.
 */
rt_err_t dhara_rtt_blk_register(struct dhara_rtt_device *dev,
                                const char *name,
                                const struct dhara_nand *nand,
                                rt_uint8_t gc_ratio);

/*
 * Sync, unregister the block device and release everything the register
 * functions allocated.  The dhara_rtt_device structure itself remains
 * the caller's property and may be registered again afterwards.
 */
rt_err_t dhara_rtt_blk_unregister(struct dhara_rtt_device *dev);

/* Commit all pending map changes (RT_DEVICE_CTRL_BLK_SYNC equivalent). */
rt_err_t dhara_rtt_sync(rt_device_t dev);

/*
 * Erase the whole logical device: every sector is trimmed and the empty
 * map is synced.  This destroys all data on the device.
 */
rt_err_t dhara_rtt_format(rt_device_t dev);

/* Usable capacity in logical sectors, or 0 for an invalid device. */
rt_uint64_t dhara_rtt_sector_count(rt_device_t dev);

#ifdef PKG_DHARA_USING_MTD_NAND
/*
 * Register a block device on top of an RT-Thread MTD NAND device (one
 * registered with rt_mtd_nand_register_device()).  The MTD driver must
 * handle ECC in its read_page/write_page operations and report
 * uncorrectable errors as RT_MTD_EECC; see README.md for the exact
 * contract this adapter relies on.
 *
 * dhara_rtt_mtd_register() uses the MTD device's block_start/block_end
 * range (or the whole chip when that range is empty).
 * dhara_rtt_mtd_register_range() takes an explicit absolute start block
 * and block count, for carving a Dhara partition out of a larger chip.
 */
rt_err_t dhara_rtt_mtd_register(struct dhara_rtt_device *dev,
                                const char *blk_name,
                                const char *mtd_name,
                                rt_uint8_t gc_ratio);
rt_err_t dhara_rtt_mtd_register_range(struct dhara_rtt_device *dev,
                                      const char *blk_name,
                                      const char *mtd_name,
                                      rt_uint32_t start_block,
                                      rt_uint32_t block_count,
                                      rt_uint8_t gc_ratio);
#endif /* PKG_DHARA_USING_MTD_NAND */

#ifdef PKG_DHARA_USING_RAM_NAND
/*
 * Register a block device on top of the RAM-backed simulated NAND.
 * Geometry comes from PKG_DHARA_RAM_LOG2_PAGE_SIZE,
 * PKG_DHARA_RAM_LOG2_PAGES_PER_BLOCK and PKG_DHARA_RAM_NUM_BLOCKS.
 *
 * The simulated chip is a singleton whose contents survive
 * dhara_rtt_blk_unregister(), so unregister/register can be used to
 * exercise resume.  dhara_rtt_ram_erase_all() returns it to a blank,
 * factory state (all pages erased, no bad blocks).
 */
rt_err_t dhara_rtt_ram_register(struct dhara_rtt_device *dev,
                                const char *blk_name,
                                rt_uint8_t gc_ratio);
void dhara_rtt_ram_erase_all(void);
/* Mark a simulated block factory-bad; for testing only. */
rt_err_t dhara_rtt_ram_inject_bad(rt_uint32_t block);
#endif /* PKG_DHARA_USING_RAM_NAND */

#ifdef __cplusplus
}
#endif

#endif /* DHARA_RTT_H_ */
