/*
 * Dhara NAND flash translation layer: RT-Thread block device
 *
 * See dhara_rtt.h for the public interface and README.md for the
 * integration contract.  All Dhara map operations are serialised with a
 * mutex: the map/journal layers and the NAND backends' scratch buffers
 * are not re-entrant.
 */

#include "dhara_rtt_internal.h"

#define DBG_TAG "dhara"
#define DBG_LVL DBG_INFO
#include <rtdbg.h>

static rt_err_t dhara_to_rt_err(dhara_error_t err)
{
    switch (err)
    {
    case DHARA_E_NONE:
        return RT_EOK;
    case DHARA_E_MAP_FULL:
    case DHARA_E_JOURNAL_FULL:
        return -RT_EFULL;
    case DHARA_E_NOT_FOUND:
        return -RT_ENOENT;
    default:
        return -RT_EIO;
    }
}

static rt_err_t sync_locked(struct dhara_rtt_device *dev)
{
    dhara_error_t err = DHARA_E_NONE;

    if (dhara_map_sync(&dev->map, &err) < 0)
    {
        LOG_E("sync failed: %s", dhara_strerror(err));
        return dhara_to_rt_err(err);
    }
    return RT_EOK;
}

/*
 * Stable presented capacity.  dhara_map_capacity() depends on the
 * journal's running bad-block estimate, which changes as bad blocks
 * are discovered and across epochs; a filesystem formatted against
 * one sector count must never see a smaller one later.  Recompute the
 * same formula with a fixed bad-block allowance instead.
 */
static dhara_sector_t fixed_capacity(struct dhara_rtt_device *dev)
{
    const struct dhara_nand *nand = dev->nand;
    rt_uint32_t bad;
    rt_uint32_t good_blocks;
    dhara_sector_t journal_capacity;
    dhara_sector_t reserve;
    dhara_sector_t safety_margin;

    if (PKG_DHARA_BAD_BLOCK_ALLOWANCE_PERCENT == 0)
    {
        return dhara_map_capacity(&dev->map);
    }

    bad = (nand->num_blocks * PKG_DHARA_BAD_BLOCK_ALLOWANCE_PERCENT + 99) /
          100;
    if (bad + 1 >= nand->num_blocks)
    {
        return 0;
    }
    good_blocks = nand->num_blocks - bad - 1;

    /* Same arithmetic as dhara_journal_capacity()/dhara_map_capacity(). */
    journal_capacity = (good_blocks << (nand->log2_ppb -
                                        dev->map.journal.log2_ppc));
    journal_capacity = (journal_capacity << dev->map.journal.log2_ppc) -
                       journal_capacity;
    reserve = journal_capacity / (dev->map.gc_ratio + 1);
    safety_margin = DHARA_MAX_RETRIES << nand->log2_ppb;
    if (reserve + safety_margin >= journal_capacity)
    {
        return 0;
    }
    return journal_capacity - reserve - safety_margin;
}

static rt_err_t dhara_blk_init(rt_device_t device)
{
    RT_UNUSED(device);
    return RT_EOK;
}

static rt_err_t dhara_blk_open(rt_device_t device, rt_uint16_t oflag)
{
    RT_UNUSED(device);
    RT_UNUSED(oflag);
    return RT_EOK;
}

static rt_err_t dhara_blk_close(rt_device_t device)
{
    struct dhara_rtt_device *dev = (struct dhara_rtt_device *)device;
    rt_err_t result;

    if (!dev->registered)
    {
        return -RT_EINVAL;
    }

    /* Last close is a natural durability point for a filesystem. */
    rt_mutex_take(dev->lock, RT_WAITING_FOREVER);
    result = sync_locked(dev);
    rt_mutex_release(dev->lock);
    return result;
}

static rt_ssize_t dhara_blk_read(rt_device_t device, rt_off_t pos,
                                 void *buffer, rt_size_t size)
{
    struct dhara_rtt_device *dev = (struct dhara_rtt_device *)device;
    rt_uint8_t *out = (rt_uint8_t *)buffer;
    rt_size_t done = 0;
    rt_err_t result = RT_EOK;

    if (!dev->registered || (buffer == RT_NULL && size != 0))
    {
        return -RT_EINVAL;
    }
    if (size == 0)
    {
        return 0;
    }
    if (pos < 0 || (rt_uint64_t)pos >= dev->sector_count)
    {
        return -RT_EINVAL;
    }
    if ((rt_uint64_t)size > dev->sector_count - (rt_uint64_t)pos)
    {
        size = (rt_size_t)(dev->sector_count - (rt_uint64_t)pos);
    }

    rt_mutex_take(dev->lock, RT_WAITING_FOREVER);
    while (done < size)
    {
        dhara_error_t err = DHARA_E_NONE;
        rt_uint64_t sector = (rt_uint64_t)pos + done;
        dhara_sector_t page = (dhara_sector_t)(sector / dev->sectors_per_page);
        rt_uint32_t offset = (rt_uint32_t)(sector % dev->sectors_per_page);
        rt_size_t chunk = dev->sectors_per_page - offset;

        if (chunk > size - done)
        {
            chunk = size - done;
        }

        if (chunk == dev->sectors_per_page)
        {
            if (dhara_map_read(&dev->map, page, out, &err) < 0)
            {
                result = dhara_to_rt_err(err);
                break;
            }
        }
        else
        {
            if (dhara_map_read(&dev->map, page, dev->page_buf, &err) < 0)
            {
                result = dhara_to_rt_err(err);
                break;
            }
            rt_memcpy(out, dev->page_buf + offset * dev->sector_size,
                      chunk * dev->sector_size);
        }

        out += chunk * dev->sector_size;
        done += chunk;
    }
    rt_mutex_release(dev->lock);

    if (done == 0 && result != RT_EOK)
    {
        return result;
    }
    return (rt_ssize_t)done;
}

static rt_ssize_t dhara_blk_write(rt_device_t device, rt_off_t pos,
                                  const void *buffer, rt_size_t size)
{
    struct dhara_rtt_device *dev = (struct dhara_rtt_device *)device;
    const rt_uint8_t *in = (const rt_uint8_t *)buffer;
    rt_size_t done = 0;
    rt_err_t result = RT_EOK;

    if (!dev->registered || (buffer == RT_NULL && size != 0))
    {
        return -RT_EINVAL;
    }
    if (size == 0)
    {
        return 0;
    }
    if (pos < 0 || (rt_uint64_t)pos >= dev->sector_count ||
        (rt_uint64_t)size > dev->sector_count - (rt_uint64_t)pos)
    {
        return -RT_EINVAL;
    }

    rt_mutex_take(dev->lock, RT_WAITING_FOREVER);
    while (done < size)
    {
        dhara_error_t err = DHARA_E_NONE;
        rt_uint64_t sector = (rt_uint64_t)pos + done;
        dhara_sector_t page = (dhara_sector_t)(sector / dev->sectors_per_page);
        rt_uint32_t offset = (rt_uint32_t)(sector % dev->sectors_per_page);
        rt_size_t chunk = dev->sectors_per_page - offset;

        if (chunk > size - done)
        {
            chunk = size - done;
        }

        if (chunk == dev->sectors_per_page)
        {
            if (dhara_map_write(&dev->map, page, in, &err) < 0)
            {
                result = dhara_to_rt_err(err);
                break;
            }
        }
        else
        {
            /* Partial page: read-modify-write the whole Dhara sector. */
            if (dhara_map_read(&dev->map, page, dev->page_buf, &err) < 0 ||
                (rt_memcpy(dev->page_buf + offset * dev->sector_size, in,
                           chunk * dev->sector_size),
                 dhara_map_write(&dev->map, page, dev->page_buf, &err) < 0))
            {
                result = dhara_to_rt_err(err);
                break;
            }
        }

        in += chunk * dev->sector_size;
        done += chunk;
    }

#ifdef PKG_DHARA_SYNC_ON_WRITE
    if (result == RT_EOK && done != 0)
    {
        result = sync_locked(dev);
    }
#endif

    rt_mutex_release(dev->lock);

    if (done == 0 && result != RT_EOK)
    {
        return result;
    }
    return (rt_ssize_t)done;
}

/* Trim [begin, end] inclusive; caller holds the lock. */
static rt_err_t erase_range_locked(struct dhara_rtt_device *dev,
                                   rt_uint64_t begin, rt_uint64_t end)
{
    rt_uint64_t sector = begin;

    while (sector <= end)
    {
        dhara_error_t err = DHARA_E_NONE;
        dhara_sector_t page = (dhara_sector_t)(sector / dev->sectors_per_page);
        rt_uint32_t offset = (rt_uint32_t)(sector % dev->sectors_per_page);
        rt_uint64_t page_end = sector + (dev->sectors_per_page - offset) - 1;

        if (page_end > end)
        {
            page_end = end;
        }

        if (offset == 0 && page_end - sector + 1 == dev->sectors_per_page)
        {
            if (dhara_map_trim(&dev->map, page, &err) < 0)
            {
                return dhara_to_rt_err(err);
            }
        }
        else
        {
            rt_uint32_t first = offset * dev->sector_size;
            rt_uint32_t length =
                (rt_uint32_t)(page_end - sector + 1) * dev->sector_size;
            rt_uint32_t i;
            rt_bool_t all_free = RT_TRUE;

            if (dhara_map_read(&dev->map, page, dev->page_buf, &err) < 0)
            {
                return dhara_to_rt_err(err);
            }
            rt_memset(dev->page_buf + first, 0xff, length);
            for (i = 0; i < dev->page_size; i++)
            {
                if (dev->page_buf[i] != 0xff)
                {
                    all_free = RT_FALSE;
                    break;
                }
            }
            if (all_free)
            {
                if (dhara_map_trim(&dev->map, page, &err) < 0)
                {
                    return dhara_to_rt_err(err);
                }
            }
            else if (dhara_map_write(&dev->map, page, dev->page_buf, &err) < 0)
            {
                return dhara_to_rt_err(err);
            }
        }

        sector = page_end + 1;
    }

    return sync_locked(dev);
}

static rt_err_t dhara_blk_control(rt_device_t device, int cmd, void *args)
{
    struct dhara_rtt_device *dev = (struct dhara_rtt_device *)device;
    rt_err_t result;

    if (!dev->registered)
    {
        return -RT_EINVAL;
    }

    switch (cmd)
    {
    case RT_DEVICE_CTRL_BLK_GETGEOME:
    {
        struct rt_device_blk_geometry *geometry =
            (struct rt_device_blk_geometry *)args;

        if (geometry == RT_NULL)
        {
            return -RT_EINVAL;
        }
        geometry->sector_count = dev->sector_count;
        geometry->bytes_per_sector = dev->sector_size;
        /*
         * The FTL hides physical eraseblocks; the smallest unit that
         * can be trimmed independently is one Dhara sector (page).
         */
        geometry->block_size = dev->page_size;
        return RT_EOK;
    }
    case RT_DEVICE_CTRL_BLK_SYNC:
        rt_mutex_take(dev->lock, RT_WAITING_FOREVER);
        result = sync_locked(dev);
        rt_mutex_release(dev->lock);
        return result;
    case RT_DEVICE_CTRL_BLK_ERASE:
    {
        struct rt_device_blk_sectors *sectors =
            (struct rt_device_blk_sectors *)args;

        if (sectors == RT_NULL || sectors->sector_begin > sectors->sector_end ||
            sectors->sector_begin >= dev->sector_count)
        {
            return -RT_EINVAL;
        }
        if (sectors->sector_end >= dev->sector_count)
        {
            sectors->sector_end = dev->sector_count - 1;
        }
        rt_mutex_take(dev->lock, RT_WAITING_FOREVER);
        result = erase_range_locked(dev, sectors->sector_begin,
                                    sectors->sector_end);
        rt_mutex_release(dev->lock);
        return result;
    }
    default:
        return -RT_ENOSYS;
    }
}

#ifdef RT_USING_DEVICE_OPS
static const struct rt_device_ops dhara_blk_ops =
{
    dhara_blk_init,
    dhara_blk_open,
    dhara_blk_close,
    dhara_blk_read,
    dhara_blk_write,
    dhara_blk_control
};
#endif /* RT_USING_DEVICE_OPS */

rt_err_t dhara_rtt_blk_register_backend(struct dhara_rtt_device *dev,
                                        const char *name,
                                        const struct dhara_nand *nand,
                                        rt_uint8_t gc_ratio,
                                        void *backend,
                                        void (*backend_free)(void *backend))
{
    dhara_error_t err = DHARA_E_NONE;
    dhara_sector_t capacity;
    rt_err_t result;

    if (dev == RT_NULL || name == RT_NULL || nand == RT_NULL)
    {
        result = -RT_EINVAL;
        goto fail_backend;
    }
    if (dev->registered)
    {
        result = -RT_EBUSY;
        goto fail_backend;
    }
    if (nand->log2_page_size < 8 || nand->log2_page_size > 16 ||
        nand->log2_ppb < 2 || nand->log2_ppb > 16 ||
        nand->num_blocks == 0 ||
        nand->num_blocks > (0xffffffffu >> nand->log2_ppb))
    {
        LOG_E("unsupported NAND geometry: page 2^%u, ppb 2^%u, blocks %u",
              nand->log2_page_size, nand->log2_ppb, nand->num_blocks);
        result = -RT_EINVAL;
        goto fail_backend;
    }

    rt_memset(dev, 0, sizeof(*dev));
    dev->nand = nand;
    dev->page_size = 1u << nand->log2_page_size;
    dev->sector_size = PKG_DHARA_SECTOR_SIZE;
    dev->backend = backend;
    dev->backend_free = backend_free;

    if (!dhara_rtt_is_pow2(dev->sector_size) ||
        dev->sector_size > dev->page_size ||
        (dev->page_size % dev->sector_size) != 0)
    {
        LOG_E("sector size %u does not divide page size %u",
              dev->sector_size, dev->page_size);
        result = -RT_EINVAL;
        goto fail;
    }
    dev->sectors_per_page = dev->page_size / dev->sector_size;

    dev->journal_buf = (rt_uint8_t *)rt_malloc(dev->page_size);
    dev->page_buf = (rt_uint8_t *)rt_malloc(dev->page_size);
    dev->lock = rt_mutex_create("dhara", RT_IPC_FLAG_FIFO);
    if (dev->journal_buf == RT_NULL || dev->page_buf == RT_NULL ||
        dev->lock == RT_NULL)
    {
        result = -RT_ENOMEM;
        goto fail;
    }

    dhara_map_init(&dev->map, nand, dev->journal_buf,
                   gc_ratio != 0 ? gc_ratio : PKG_DHARA_GC_RATIO);
    if (dhara_map_resume(&dev->map, &err) < 0)
    {
        /*
         * Per the Dhara contract a failed resume leaves an empty map:
         * this is the blank-chip case.  It is also what a chip whose
         * journal is unreadable looks like, so say so loudly.
         */
        LOG_W("no valid Dhara state found (blank or unreadable chip, "
              "dhara error %d); starting with an empty map", (int)err);
    }

    capacity = fixed_capacity(dev);
    if (capacity == 0)
    {
        LOG_E("chip too small for the bad-block allowance: capacity is 0");
        result = -RT_EIO;
        goto fail;
    }
    dev->sector_count = (rt_uint64_t)capacity * dev->sectors_per_page;
    if (dhara_map_capacity(&dev->map) < capacity)
    {
        LOG_W("bad blocks exceed the %d%% allowance: writes near the "
              "end of the device may fail with a full map",
              PKG_DHARA_BAD_BLOCK_ALLOWANCE_PERCENT);
    }

    dev->parent.type = RT_Device_Class_Block;
#ifdef RT_USING_DEVICE_OPS
    dev->parent.ops = &dhara_blk_ops;
#else
    dev->parent.init = dhara_blk_init;
    dev->parent.open = dhara_blk_open;
    dev->parent.close = dhara_blk_close;
    dev->parent.read = dhara_blk_read;
    dev->parent.write = dhara_blk_write;
    dev->parent.control = dhara_blk_control;
#endif
    dev->parent.rx_indicate = RT_NULL;
    dev->parent.tx_complete = RT_NULL;
    dev->parent.user_data = dev;

    /* Set before registering so the ops never see a half-ready device. */
    dev->registered = RT_TRUE;
    result = rt_device_register(&dev->parent, name,
                                RT_DEVICE_FLAG_RDWR |
                                RT_DEVICE_FLAG_STANDALONE);
    if (result != RT_EOK)
    {
        goto fail;
    }
    LOG_I("%s: %u-byte sectors x %u (%u-byte pages, %u blocks)",
          name, dev->sector_size, (rt_uint32_t)dev->sector_count,
          dev->page_size, nand->num_blocks);
    return RT_EOK;

fail:
    if (dev->lock != RT_NULL)
    {
        rt_mutex_delete(dev->lock);
    }
    rt_free(dev->journal_buf);
    rt_free(dev->page_buf);
    if (dev->backend_free != RT_NULL)
    {
        dev->backend_free(dev->backend);
    }
    rt_memset(dev, 0, sizeof(*dev));
    return result;

fail_backend:
    if (backend_free != RT_NULL)
    {
        backend_free(backend);
    }
    return result;
}

rt_err_t dhara_rtt_blk_register(struct dhara_rtt_device *dev,
                                const char *name,
                                const struct dhara_nand *nand,
                                rt_uint8_t gc_ratio)
{
    return dhara_rtt_blk_register_backend(dev, name, nand, gc_ratio,
                                          RT_NULL, RT_NULL);
}

rt_err_t dhara_rtt_blk_unregister(struct dhara_rtt_device *dev)
{
    rt_err_t result;

    if (dev == RT_NULL || !dev->registered)
    {
        return -RT_EINVAL;
    }
    if (dev->parent.ref_count != 0)
    {
        return -RT_EBUSY;
    }

    rt_mutex_take(dev->lock, RT_WAITING_FOREVER);
    result = sync_locked(dev);
    rt_mutex_release(dev->lock);
    if (result != RT_EOK)
    {
        return result;
    }

    result = rt_device_unregister(&dev->parent);
    if (result != RT_EOK)
    {
        return result;
    }

    rt_mutex_delete(dev->lock);
    rt_free(dev->journal_buf);
    rt_free(dev->page_buf);
    if (dev->backend_free != RT_NULL)
    {
        dev->backend_free(dev->backend);
    }
    rt_memset(dev, 0, sizeof(*dev));
    return RT_EOK;
}

rt_err_t dhara_rtt_sync(rt_device_t device)
{
    struct dhara_rtt_device *dev = (struct dhara_rtt_device *)device;
    rt_err_t result;

    if (dev == RT_NULL || !dev->registered)
    {
        return -RT_EINVAL;
    }
    rt_mutex_take(dev->lock, RT_WAITING_FOREVER);
    result = sync_locked(dev);
    rt_mutex_release(dev->lock);
    return result;
}

rt_err_t dhara_rtt_format(rt_device_t device)
{
    struct dhara_rtt_device *dev = (struct dhara_rtt_device *)device;
    rt_err_t result;

    if (dev == RT_NULL || !dev->registered)
    {
        return -RT_EINVAL;
    }
    rt_mutex_take(dev->lock, RT_WAITING_FOREVER);
    dhara_map_clear(&dev->map);
    result = sync_locked(dev);
    rt_mutex_release(dev->lock);
    return result;
}

rt_uint64_t dhara_rtt_sector_count(rt_device_t device)
{
    struct dhara_rtt_device *dev = (struct dhara_rtt_device *)device;

    if (dev == RT_NULL || !dev->registered)
    {
        return 0;
    }
    return dev->sector_count;
}
