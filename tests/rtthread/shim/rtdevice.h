/* Host shim: see rtthread.h in this directory. */

#ifndef DHARA_TEST_RTDEVICE_H_
#define DHARA_TEST_RTDEVICE_H_

#include <rtthread.h>

struct rt_device_blk_geometry
{
    rt_uint64_t sector_count;
    rt_uint32_t bytes_per_sector;
    rt_uint32_t block_size;
};

struct rt_device_blk_sectors
{
    rt_uint64_t sector_begin;
    rt_uint64_t sector_end;
};

#ifdef RT_USING_MTD_NAND
#include <drivers/mtd_nand.h>
#endif

#endif /* DHARA_TEST_RTDEVICE_H_ */
