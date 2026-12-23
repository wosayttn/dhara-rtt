/*
 * Dhara RT-Thread port sample: MSH commands for bring-up.
 *
 *   dhara_ram_test              self-test on the simulated NAND
 *   dhara_mtd_init dhara0 nand0 register dhara0 on MTD device nand0
 *   dhara_info dhara0           print block device geometry
 *   dhara_format dhara0 yes     erase the whole logical device
 *
 * dhara_ram_test erases the simulated chip.  dhara_format destroys all
 * data on the named device and therefore requires the literal "yes".
 */

#include <rtthread.h>
#include <rtdevice.h>
#ifdef RT_USING_FINSH
#include <finsh.h>
#endif
#include "dhara_rtt.h"

#define DBG_TAG "dhara.sample"
#define DBG_LVL DBG_INFO
#include <rtdbg.h>

static struct dhara_rtt_device sample_dev;

static void print_geometry(const char *name)
{
    rt_device_t dev = rt_device_find(name);
    struct rt_device_blk_geometry geometry;

    if (dev == RT_NULL)
    {
        rt_kprintf("%s: not found\n", name);
        return;
    }
    if (rt_device_control(dev, RT_DEVICE_CTRL_BLK_GETGEOME, &geometry) !=
        RT_EOK)
    {
        rt_kprintf("%s: GETGEOME failed\n", name);
        return;
    }
    rt_kprintf("%s: %u sectors x %u bytes, erase unit %u bytes\n", name,
               (rt_uint32_t)geometry.sector_count,
               geometry.bytes_per_sector, geometry.block_size);
}

#ifdef PKG_DHARA_USING_RAM_NAND
static rt_err_t verify_pattern(rt_device_t dev, rt_uint32_t sectors,
                               rt_uint32_t sector_size)
{
    rt_uint8_t *buffer = (rt_uint8_t *)rt_malloc(sector_size);
    rt_uint32_t sector;
    rt_uint32_t i;
    rt_err_t result = RT_EOK;

    if (buffer == RT_NULL)
    {
        return -RT_ENOMEM;
    }

    for (sector = 0; sector < sectors; sector++)
    {
        if (rt_device_read(dev, sector, buffer, 1) != 1)
        {
            rt_kprintf("read sector %u failed\n", sector);
            result = -RT_EIO;
            break;
        }
        for (i = 0; i < sector_size; i++)
        {
            if (buffer[i] != (rt_uint8_t)(sector + i))
            {
                rt_kprintf("sector %u byte %u: got 0x%02x\n",
                           sector, i, buffer[i]);
                result = -RT_EIO;
                break;
            }
        }
        if (result != RT_EOK)
        {
            break;
        }
    }

    rt_free(buffer);
    return result;
}

static int dhara_ram_test(int argc, char **argv)
{
    const char *name = "dhara0";
    rt_device_t dev;
    struct rt_device_blk_geometry geometry;
    rt_uint8_t *buffer;
    rt_uint32_t sector;
    rt_uint32_t i;
    rt_uint32_t test_sectors;
    rt_err_t result;

    RT_UNUSED(argc);
    RT_UNUSED(argv);

    dhara_rtt_ram_erase_all();
    /* A couple of factory-bad blocks, as on real NAND. */
    (void)dhara_rtt_ram_inject_bad(3);
    (void)dhara_rtt_ram_inject_bad(17);

    result = dhara_rtt_ram_register(&sample_dev, name, PKG_DHARA_GC_RATIO);
    if (result != RT_EOK)
    {
        rt_kprintf("dhara_ram_test: register failed (%d)\n", result);
        return result;
    }
    print_geometry(name);

    dev = rt_device_find(name);
    if (rt_device_control(dev, RT_DEVICE_CTRL_BLK_GETGEOME, &geometry) !=
        RT_EOK)
    {
        result = -RT_EIO;
        goto out;
    }
    test_sectors = geometry.sector_count > 64 ? 64 :
                   (rt_uint32_t)geometry.sector_count;
    buffer = (rt_uint8_t *)rt_malloc(geometry.bytes_per_sector);
    if (buffer == RT_NULL)
    {
        result = -RT_ENOMEM;
        goto out;
    }

    for (sector = 0; sector < test_sectors; sector++)
    {
        for (i = 0; i < geometry.bytes_per_sector; i++)
        {
            buffer[i] = (rt_uint8_t)(sector + i);
        }
        if (rt_device_write(dev, sector, buffer, 1) != 1)
        {
            rt_kprintf("write sector %u failed\n", sector);
            rt_free(buffer);
            result = -RT_EIO;
            goto out;
        }
    }
    rt_free(buffer);

    result = dhara_rtt_sync(dev);
    if (result == RT_EOK)
    {
        result = verify_pattern(dev, test_sectors,
                                geometry.bytes_per_sector);
    }
    if (result != RT_EOK)
    {
        goto out;
    }
    rt_kprintf("write/read %u sectors: OK\n", test_sectors);

    /* Unregister and register again: state must resume from the chip. */
    result = dhara_rtt_blk_unregister(&sample_dev);
    if (result != RT_EOK)
    {
        goto out;
    }
    result = dhara_rtt_ram_register(&sample_dev, name, PKG_DHARA_GC_RATIO);
    if (result != RT_EOK)
    {
        goto out;
    }
    dev = rt_device_find(name);
    result = verify_pattern(dev, test_sectors, geometry.bytes_per_sector);
    if (result == RT_EOK)
    {
        rt_kprintf("resume after re-register: OK\n");
    }

out:
    if (sample_dev.registered)
    {
        (void)dhara_rtt_blk_unregister(&sample_dev);
    }
    rt_kprintf("dhara_ram_test: %s\n", result == RT_EOK ? "PASS" : "FAIL");
    return result;
}
MSH_CMD_EXPORT(dhara_ram_test, Dhara self-test on simulated NAND);
#endif /* PKG_DHARA_USING_RAM_NAND */

#ifdef PKG_DHARA_USING_MTD_NAND
static int dhara_mtd_init(int argc, char **argv)
{
    rt_err_t result;

    if (argc != 3)
    {
        rt_kprintf("usage: dhara_mtd_init <blk_name> <mtd_name>\n");
        return -RT_EINVAL;
    }
    result = dhara_rtt_mtd_register(&sample_dev, argv[1], argv[2],
                                    PKG_DHARA_GC_RATIO);
    if (result == RT_EOK)
    {
        print_geometry(argv[1]);
    }
    else
    {
        rt_kprintf("dhara_mtd_init: failed (%d)\n", result);
    }
    return result;
}
MSH_CMD_EXPORT(dhara_mtd_init, Register Dhara block device on MTD NAND);
#endif /* PKG_DHARA_USING_MTD_NAND */

static int dhara_info(int argc, char **argv)
{
    if (argc != 2)
    {
        rt_kprintf("usage: dhara_info <blk_name>\n");
        return -RT_EINVAL;
    }
    print_geometry(argv[1]);
    return RT_EOK;
}
MSH_CMD_EXPORT(dhara_info, Print Dhara block device geometry);

static int dhara_format(int argc, char **argv)
{
    rt_device_t dev;
    rt_err_t result;

    if (argc != 3 || rt_strcmp(argv[2], "yes") != 0)
    {
        rt_kprintf("usage: dhara_format <blk_name> yes"
                   "  (destroys all data)\n");
        return -RT_EINVAL;
    }
    dev = rt_device_find(argv[1]);
    if (dev == RT_NULL)
    {
        rt_kprintf("%s: not found\n", argv[1]);
        return -RT_ENOENT;
    }
    result = dhara_rtt_format(dev);
    rt_kprintf("dhara_format %s: %s\n", argv[1],
               result == RT_EOK ? "OK" : "FAIL");
    return result;
}
MSH_CMD_EXPORT(dhara_format, Erase a Dhara block device);
