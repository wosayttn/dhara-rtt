/*
 * Host test for the Dhara RT-Thread port with the RAM backend.
 * Geometry (from the Makefile): 2048-byte pages, 64 pages/block,
 * 64 blocks, 512-byte logical sectors => 4 sectors per Dhara page,
 * which exercises the read-modify-write path.
 */

#include <assert.h>
#include <stdio.h>
#include <string.h>

#include <rtthread.h>
#include <rtdevice.h>
#include "dhara_rtt.h"

#define SECTOR_SIZE 512
#define TEST_SECTORS 130    /* crosses many pages, not page-aligned */

static struct dhara_rtt_device dev;
static uint8_t buffer[SECTOR_SIZE * 8];

static void fill_sector(uint8_t *data, uint32_t sector, uint8_t seed)
{
    uint32_t i;

    for (i = 0; i < SECTOR_SIZE; i++)
    {
        data[i] = (uint8_t)(seed + sector * 7 + i);
    }
}

static void check_sector(const uint8_t *data, uint32_t sector, uint8_t seed)
{
    uint8_t expect[SECTOR_SIZE];

    fill_sector(expect, sector, seed);
    assert(memcmp(data, expect, SECTOR_SIZE) == 0);
}

static void check_free(rt_device_t blk, uint32_t sector)
{
    uint32_t i;

    assert(rt_device_read(blk, sector, buffer, 1) == 1);
    for (i = 0; i < SECTOR_SIZE; i++)
    {
        assert(buffer[i] == 0xff);
    }
}

int main(void)
{
    rt_device_t blk;
    struct rt_device_blk_geometry geometry;
    struct rt_device_blk_sectors range;
    uint32_t sector;

    dhara_rtt_ram_erase_all();
    assert(dhara_rtt_ram_inject_bad(3) == RT_EOK);
    assert(dhara_rtt_ram_inject_bad(17) == RT_EOK);
    assert(dhara_rtt_ram_inject_bad(63) == RT_EOK);

    assert(dhara_rtt_ram_register(&dev, "dhara0", 4) == RT_EOK);
    blk = rt_device_find("dhara0");
    assert(blk != NULL);
    assert(rt_device_control(blk, RT_DEVICE_CTRL_BLK_GETGEOME,
                             &geometry) == RT_EOK);
    assert(geometry.bytes_per_sector == SECTOR_SIZE);
    assert(geometry.block_size == 2048);
    assert(geometry.sector_count > TEST_SECTORS);
    assert(dhara_rtt_sector_count(blk) == geometry.sector_count);
    printf("geometry: %llu sectors x %u bytes\n",
           (unsigned long long)geometry.sector_count,
           geometry.bytes_per_sector);

    /* Blank device reads back as 0xff. */
    check_free(blk, 0);
    check_free(blk, TEST_SECTORS - 1);

    /* Write one sector at a time (partial-page RMW), then verify. */
    for (sector = 0; sector < TEST_SECTORS; sector++)
    {
        fill_sector(buffer, sector, 0x10);
        assert(rt_device_write(blk, sector, buffer, 1) == 1);
    }
    for (sector = 0; sector < TEST_SECTORS; sector++)
    {
        assert(rt_device_read(blk, sector, buffer, 1) == 1);
        check_sector(buffer, sector, 0x10);
    }

    /* Multi-sector write spanning page boundaries. */
    for (sector = 0; sector < 8; sector++)
    {
        fill_sector(buffer + sector * SECTOR_SIZE, 200 + sector, 0x40);
    }
    assert(rt_device_write(blk, 200, buffer, 8) == 8);
    memset(buffer, 0, sizeof(buffer));
    assert(rt_device_read(blk, 200, buffer, 8) == 8);
    for (sector = 0; sector < 8; sector++)
    {
        check_sector(buffer + sector * SECTOR_SIZE, 200 + sector, 0x40);
    }

    /* Overwrite one sector; its page neighbours must survive. */
    fill_sector(buffer, 5, 0x90);
    assert(rt_device_write(blk, 5, buffer, 1) == 1);
    assert(rt_device_read(blk, 4, buffer, 1) == 1);
    check_sector(buffer, 4, 0x10);
    assert(rt_device_read(blk, 5, buffer, 1) == 1);
    check_sector(buffer, 5, 0x90);
    assert(rt_device_read(blk, 6, buffer, 1) == 1);
    check_sector(buffer, 6, 0x10);

    /* Out-of-range accesses are rejected, not wrapped. */
    assert(rt_device_write(blk, (rt_off_t)geometry.sector_count,
                           buffer, 1) < 0);
    assert(rt_device_read(blk, -1, buffer, 1) < 0);

    /* Erase a partial page plus a whole page: neighbours survive. */
    range.sector_begin = 9;
    range.sector_end = 15;
    assert(rt_device_control(blk, RT_DEVICE_CTRL_BLK_ERASE, &range) ==
           RT_EOK);
    assert(rt_device_read(blk, 8, buffer, 1) == 1);
    check_sector(buffer, 8, 0x10);
    for (sector = 9; sector <= 15; sector++)
    {
        check_free(blk, sector);
    }
    assert(rt_device_read(blk, 16, buffer, 1) == 1);
    check_sector(buffer, 16, 0x10);

    /* Sync, unregister, re-register: state must resume. */
    assert(rt_device_control(blk, RT_DEVICE_CTRL_BLK_SYNC, NULL) == RT_EOK);
    assert(dhara_rtt_blk_unregister(&dev) == RT_EOK);
    assert(rt_device_find("dhara0") == NULL);

    assert(dhara_rtt_ram_register(&dev, "dhara0", 4) == RT_EOK);
    blk = rt_device_find("dhara0");
    assert(blk != NULL);
    for (sector = 0; sector < TEST_SECTORS; sector++)
    {
        if (sector >= 9 && sector <= 15)
        {
            check_free(blk, sector);
        }
        else
        {
            assert(rt_device_read(blk, sector, buffer, 1) == 1);
            check_sector(buffer, sector, sector == 5 ? 0x90 : 0x10);
        }
    }
    assert(rt_device_read(blk, 207, buffer, 1) == 1);
    check_sector(buffer, 207, 0x40);
    printf("resume: OK\n");

    /* Open/close syncs; unregister while open is refused. */
    assert(rt_device_open(blk, RT_DEVICE_FLAG_RDWR) == RT_EOK);
    assert(dhara_rtt_blk_unregister(&dev) == -RT_EBUSY);
    fill_sector(buffer, 300, 0x55);
    assert(rt_device_write(blk, 300, buffer, 1) == 1);
    assert(rt_device_close(blk) == RT_EOK);

    /*
     * Stress: fill most of the device, rewrite it all (forcing garbage
     * collection and block recycling), trim half, rewrite again.
     */
    {
        const uint32_t stress_sectors = 6000;
        uint32_t round;

        for (round = 0; round < 2; round++)
        {
            for (sector = 0; sector < stress_sectors; sector++)
            {
                fill_sector(buffer, sector, (uint8_t)(0x20 + round));
                assert(rt_device_write(blk, sector, buffer, 1) == 1);
            }
            assert(dhara_rtt_sync(blk) == RT_EOK);
            for (sector = 0; sector < stress_sectors; sector += 97)
            {
                assert(rt_device_read(blk, sector, buffer, 1) == 1);
                check_sector(buffer, sector, (uint8_t)(0x20 + round));
            }
            assert(rt_device_read(blk, stress_sectors - 1, buffer, 1) == 1);
            check_sector(buffer, stress_sectors - 1,
                         (uint8_t)(0x20 + round));
        }
        range.sector_begin = 0;
        range.sector_end = stress_sectors / 2 - 1;
        assert(rt_device_control(blk, RT_DEVICE_CTRL_BLK_ERASE, &range) ==
               RT_EOK);
        check_free(blk, 0);
        assert(rt_device_read(blk, stress_sectors - 1, buffer, 1) == 1);
        check_sector(buffer, stress_sectors - 1, 0x21);
        printf("stress/GC: OK\n");
    }

    /* Format empties the device, durably. */
    assert(dhara_rtt_format(blk) == RT_EOK);
    check_free(blk, 0);
    check_free(blk, 300);
    assert(dhara_rtt_blk_unregister(&dev) == RT_EOK);
    assert(dhara_rtt_ram_register(&dev, "dhara0", 4) == RT_EOK);
    blk = rt_device_find("dhara0");
    check_free(blk, 0);
    /* Presented capacity must not shrink as bad blocks are discovered. */
    assert(dhara_rtt_sector_count(blk) == geometry.sector_count);
    assert(dhara_rtt_blk_unregister(&dev) == RT_EOK);

    printf("test_ram: PASS\n");
    return 0;
}
