/*
 * Host test for the Dhara RT-Thread MTD NAND backend, against a fake
 * rt_mtd_nand_device.  The Dhara partition is blocks [8, 72) of an
 * 80-block chip; blocks outside it must never be touched.  The fake
 * driver has no move_page, so the copy fallback is exercised, and it
 * can inject ECC-corrected / ECC-error / erased-page-ECC results.
 */

#include <assert.h>
#include <stdio.h>
#include <string.h>

#include <rtthread.h>
#include <rtdevice.h>
#include "dhara_rtt.h"

#define PAGE_SIZE       2048
#define PAGES_PER_BLOCK 64
#define BLOCK_TOTAL     80
#define PART_START      8
#define PART_BLOCKS     64
#define SECTOR_SIZE     512

static uint8_t chip[BLOCK_TOTAL * PAGES_PER_BLOCK * PAGE_SIZE];
static uint8_t bad[BLOCK_TOTAL];
static uint32_t erase_count[BLOCK_TOTAL];
static int ecc_mode;    /* 0 normal, 1 corrected, 2 error, 3 erased-ECC */

static uint8_t *page_ptr(rt_off_t page)
{
    return chip + (size_t)page * PAGE_SIZE;
}

static rt_err_t fake_read_page(struct rt_mtd_nand_device *device,
                               rt_off_t page, rt_uint8_t *data,
                               rt_uint32_t data_len, rt_uint8_t *spare,
                               rt_uint32_t spare_len)
{
    uint32_t i;
    int erased = 1;

    (void)device;
    assert(page >= 0 && page < BLOCK_TOTAL * PAGES_PER_BLOCK);
    assert(data_len == PAGE_SIZE && spare == NULL && spare_len == 0);
    memcpy(data, page_ptr(page), PAGE_SIZE);
    for (i = 0; i < PAGE_SIZE; i++)
    {
        if (data[i] != 0xff)
        {
            erased = 0;
            break;
        }
    }
    if (ecc_mode == 1)
    {
        return RT_MTD_EECC_CORRECT;
    }
    if (ecc_mode == 2)
    {
        return RT_MTD_EECC;
    }
    if (ecc_mode == 3 && erased)
    {
        return RT_MTD_EECC;     /* some controllers do this */
    }
    return RT_EOK;
}

static rt_err_t fake_write_page(struct rt_mtd_nand_device *device,
                                rt_off_t page, const rt_uint8_t *data,
                                rt_uint32_t data_len,
                                const rt_uint8_t *spare,
                                rt_uint32_t spare_len)
{
    uint32_t i;

    (void)device;
    assert(page >= 0 && page < BLOCK_TOTAL * PAGES_PER_BLOCK);
    assert(data_len == PAGE_SIZE && spare == NULL && spare_len == 0);
    if (bad[page / PAGES_PER_BLOCK])
    {
        return RT_MTD_EIO;
    }
    for (i = 0; i < PAGE_SIZE; i++)
    {
        assert(page_ptr(page)[i] == 0xff);  /* program once, erased only */
    }
    memcpy(page_ptr(page), data, PAGE_SIZE);
    return RT_EOK;
}

static rt_err_t fake_erase_block(struct rt_mtd_nand_device *device,
                                 rt_uint32_t block)
{
    (void)device;
    assert(block < BLOCK_TOTAL);
    erase_count[block]++;
    if (bad[block])
    {
        return RT_MTD_EIO;
    }
    memset(chip + (size_t)block * PAGES_PER_BLOCK * PAGE_SIZE, 0xff,
           PAGES_PER_BLOCK * PAGE_SIZE);
    return RT_EOK;
}

static rt_err_t fake_check_block(struct rt_mtd_nand_device *device,
                                 rt_uint32_t block)
{
    (void)device;
    assert(block < BLOCK_TOTAL);
    return bad[block] ? -RT_EIO : RT_EOK;
}

static rt_err_t fake_mark_badblock(struct rt_mtd_nand_device *device,
                                   rt_uint32_t block)
{
    (void)device;
    assert(block < BLOCK_TOTAL);
    bad[block] = 1;
    return RT_EOK;
}

#ifdef TEST_MOVE_PAGE
static rt_err_t fake_move_page(struct rt_mtd_nand_device *device,
                               rt_off_t src_page, rt_off_t dst_page)
{
    uint8_t buffer[PAGE_SIZE];

    /* Internal copy still goes through ECC on real hardware. */
    if (fake_read_page(device, src_page, buffer, PAGE_SIZE, NULL, 0) !=
        RT_EOK)
    {
        return RT_MTD_EECC;
    }
    return fake_write_page(device, dst_page, buffer, PAGE_SIZE, NULL, 0);
}
#endif

static const struct rt_mtd_nand_driver_ops fake_ops =
{
    NULL,               /* read_id */
    fake_read_page,
    fake_write_page,
#ifdef TEST_MOVE_PAGE
    fake_move_page,
#else
    NULL,               /* move_page: force the copy fallback */
#endif
    fake_erase_block,
    fake_check_block,
    fake_mark_badblock
};

static struct rt_mtd_nand_device fake_mtd;
static struct dhara_rtt_device dev;
static uint8_t buffer[SECTOR_SIZE];

static void fill_sector(uint8_t *data, uint32_t sector)
{
    uint32_t i;

    for (i = 0; i < SECTOR_SIZE; i++)
    {
        data[i] = (uint8_t)(sector * 3 + i);
    }
}

static void check_sector(rt_device_t blk, uint32_t sector)
{
    uint8_t expect[SECTOR_SIZE];

    fill_sector(expect, sector);
    assert(rt_device_read(blk, sector, buffer, 1) == 1);
    assert(memcmp(buffer, expect, SECTOR_SIZE) == 0);
}

int main(void)
{
    rt_device_t blk;
    struct rt_device_blk_geometry geometry;
    uint32_t sector;
    uint32_t block;
    dhara_error_t err;

    memset(chip, 0xff, sizeof(chip));
    memset(bad, 0, sizeof(bad));
    bad[PART_START + 2] = 1;    /* factory-bad inside the partition */
    bad[PART_START + 40] = 1;
    bad[1] = 1;                 /* outside: must be ignored */

    memset(&fake_mtd, 0, sizeof(fake_mtd));
    fake_mtd.page_size = PAGE_SIZE;
    fake_mtd.oob_size = 64;
    fake_mtd.pages_per_block = PAGES_PER_BLOCK;
    fake_mtd.block_total = BLOCK_TOTAL;
    fake_mtd.block_start = 0;
    fake_mtd.block_end = BLOCK_TOTAL;
    fake_mtd.ops = &fake_ops;
    assert(rt_mtd_nand_register_device("nand0", &fake_mtd) == RT_EOK);

    /* Erased pages reporting ECC errors must still look free, or the
     * journal can never find its head on a blank chip. */
    ecc_mode = 3;
    assert(dhara_rtt_mtd_register_range(&dev, "dhara0", "nand0",
                                        PART_START, PART_BLOCKS, 4) ==
           RT_EOK);
    blk = rt_device_find("dhara0");
    assert(blk != NULL);
    assert(rt_device_control(blk, RT_DEVICE_CTRL_BLK_GETGEOME,
                             &geometry) == RT_EOK);
    assert(geometry.bytes_per_sector == SECTOR_SIZE);
    assert(geometry.sector_count > 200);
    printf("geometry: %llu sectors x %u bytes\n",
           (unsigned long long)geometry.sector_count,
           geometry.bytes_per_sector);

    for (sector = 0; sector < 200; sector++)
    {
        fill_sector(buffer, sector);
        assert(rt_device_write(blk, sector, buffer, 1) == 1);
    }
    assert(dhara_rtt_sync(blk) == RT_EOK);
    ecc_mode = 0;
    for (sector = 0; sector < 200; sector++)
    {
        check_sector(blk, sector);
    }

    /* ECC-corrected reads are success; uncorrectable reads are E_ECC
     * at the Dhara layer and -RT_EIO at the block layer. */
    ecc_mode = 1;
    check_sector(blk, 42);
    ecc_mode = 2;
    assert(rt_device_read(blk, 42, buffer, 1) < 0);
    err = DHARA_E_NONE;
    assert(dhara_nand_read(dev.nand, 0, 0, 16, buffer, &err) < 0);
    assert(err == DHARA_E_ECC);
    ecc_mode = 0;

    /* Resume on the same chip through a fresh registration. */
    assert(dhara_rtt_blk_unregister(&dev) == RT_EOK);
    assert(dhara_rtt_mtd_register_range(&dev, "dhara0", "nand0",
                                        PART_START, PART_BLOCKS, 4) ==
           RT_EOK);
    blk = rt_device_find("dhara0");
    for (sector = 0; sector < 200; sector++)
    {
        check_sector(blk, sector);
    }
    printf("resume: OK\n");
    assert(dhara_rtt_blk_unregister(&dev) == RT_EOK);

    /* Nothing outside the partition was erased or programmed. */
    for (block = 0; block < BLOCK_TOTAL; block++)
    {
        if (block < PART_START || block >= PART_START + PART_BLOCKS)
        {
            uint32_t i;
            const uint8_t *data =
                chip + (size_t)block * PAGES_PER_BLOCK * PAGE_SIZE;

            assert(erase_count[block] == 0);
            for (i = 0; i < PAGES_PER_BLOCK * PAGE_SIZE; i++)
            {
                assert(data[i] == 0xff);
            }
        }
    }
    printf("partition isolation: OK\n");

    /* Unknown MTD device and bad ranges fail cleanly. */
    assert(dhara_rtt_mtd_register(&dev, "dhara1", "nope", 4) == -RT_ENOENT);
    assert(dhara_rtt_mtd_register_range(&dev, "dhara1", "nand0",
                                        70, 20, 4) == -RT_EINVAL);

    printf("test_mtd: PASS\n");
    return 0;
}
