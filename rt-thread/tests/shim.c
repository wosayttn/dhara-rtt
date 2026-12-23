/* Host shim implementation: see shim/rtthread.h. */

#include <rtthread.h>
#include <rtdevice.h>

rt_mutex_t rt_mutex_create(const char *name, rt_uint8_t flag)
{
    rt_mutex_t mutex = (rt_mutex_t)malloc(sizeof(*mutex));

    (void)name;
    (void)flag;
    if (mutex != NULL)
    {
        mutex->locked = 0;
    }
    return mutex;
}

rt_err_t rt_mutex_delete(rt_mutex_t mutex)
{
    free(mutex);
    return RT_EOK;
}

rt_err_t rt_mutex_take(rt_mutex_t mutex, int32_t timeout)
{
    (void)timeout;
    assert(mutex != NULL && !mutex->locked);    /* deadlock detector */
    mutex->locked = 1;
    return RT_EOK;
}

rt_err_t rt_mutex_release(rt_mutex_t mutex)
{
    assert(mutex != NULL && mutex->locked);
    mutex->locked = 0;
    return RT_EOK;
}

#define MAX_DEVICES 16
static rt_device_t devices[MAX_DEVICES];

rt_err_t rt_device_register(rt_device_t dev, const char *name,
                            rt_uint16_t flags)
{
    int i;

    if (dev == NULL || name == NULL || rt_device_find(name) != NULL)
    {
        return -RT_EINVAL;
    }
    for (i = 0; i < MAX_DEVICES; i++)
    {
        if (devices[i] == NULL)
        {
            strncpy(dev->parent.name, name, sizeof(dev->parent.name) - 1);
            dev->parent.name[sizeof(dev->parent.name) - 1] = '\0';
            dev->flag = flags;
            dev->ref_count = 0;
            devices[i] = dev;
            return RT_EOK;
        }
    }
    return -RT_ENOMEM;
}

rt_err_t rt_device_unregister(rt_device_t dev)
{
    int i;

    for (i = 0; i < MAX_DEVICES; i++)
    {
        if (devices[i] == dev)
        {
            devices[i] = NULL;
            return RT_EOK;
        }
    }
    return -RT_ENOENT;
}

rt_device_t rt_device_find(const char *name)
{
    int i;

    for (i = 0; i < MAX_DEVICES; i++)
    {
        if (devices[i] != NULL &&
            strcmp(devices[i]->parent.name, name) == 0)
        {
            return devices[i];
        }
    }
    return NULL;
}

rt_err_t rt_device_open(rt_device_t dev, rt_uint16_t oflag)
{
    rt_err_t result = RT_EOK;

    if (dev == NULL)
    {
        return -RT_EINVAL;
    }
    if (dev->ref_count == 0)
    {
#ifdef RT_USING_DEVICE_OPS
        if (dev->ops != NULL && dev->ops->open != NULL)
        {
            result = dev->ops->open(dev, oflag);
        }
#else
        if (dev->open != NULL)
        {
            result = dev->open(dev, oflag);
        }
#endif
    }
    if (result == RT_EOK)
    {
        dev->ref_count++;
        dev->open_flag = oflag;
    }
    return result;
}

rt_err_t rt_device_close(rt_device_t dev)
{
    rt_err_t result = RT_EOK;

    if (dev == NULL || dev->ref_count == 0)
    {
        return -RT_EINVAL;
    }
    dev->ref_count--;
    if (dev->ref_count == 0)
    {
#ifdef RT_USING_DEVICE_OPS
        if (dev->ops != NULL && dev->ops->close != NULL)
        {
            result = dev->ops->close(dev);
        }
#else
        if (dev->close != NULL)
        {
            result = dev->close(dev);
        }
#endif
    }
    return result;
}

rt_ssize_t rt_device_read(rt_device_t dev, rt_off_t pos, void *buffer,
                          rt_size_t size)
{
#ifdef RT_USING_DEVICE_OPS
    return dev->ops->read(dev, pos, buffer, size);
#else
    return dev->read(dev, pos, buffer, size);
#endif
}

rt_ssize_t rt_device_write(rt_device_t dev, rt_off_t pos, const void *buffer,
                           rt_size_t size)
{
#ifdef RT_USING_DEVICE_OPS
    return dev->ops->write(dev, pos, buffer, size);
#else
    return dev->write(dev, pos, buffer, size);
#endif
}

rt_err_t rt_device_control(rt_device_t dev, int cmd, void *args)
{
#ifdef RT_USING_DEVICE_OPS
    return dev->ops->control(dev, cmd, args);
#else
    return dev->control(dev, cmd, args);
#endif
}

#ifdef RT_USING_MTD_NAND
/* Mirrors components/drivers/mtd/mtd_nand.c dispatch behaviour. */

rt_err_t rt_mtd_nand_register_device(const char *name,
                                     struct rt_mtd_nand_device *device)
{
    device->parent.type = RT_Device_Class_MTD;
    return rt_device_register(&device->parent, name,
                              RT_DEVICE_FLAG_RDWR |
                              RT_DEVICE_FLAG_STANDALONE);
}

rt_err_t rt_mtd_nand_read(struct rt_mtd_nand_device *device, rt_off_t page,
                          rt_uint8_t *data, rt_uint32_t data_len,
                          rt_uint8_t *spare, rt_uint32_t spare_len)
{
    assert(device->ops->read_page != NULL);
    return device->ops->read_page(device, page, data, data_len,
                                  spare, spare_len);
}

rt_err_t rt_mtd_nand_write(struct rt_mtd_nand_device *device, rt_off_t page,
                           const rt_uint8_t *data, rt_uint32_t data_len,
                           const rt_uint8_t *spare, rt_uint32_t spare_len)
{
    assert(device->ops->write_page != NULL);
    return device->ops->write_page(device, page, data, data_len,
                                   spare, spare_len);
}

rt_err_t rt_mtd_nand_move_page(struct rt_mtd_nand_device *device,
                               rt_off_t src_page, rt_off_t dst_page)
{
    assert(device->ops->move_page != NULL);
    return device->ops->move_page(device, src_page, dst_page);
}

rt_err_t rt_mtd_nand_erase_block(struct rt_mtd_nand_device *device,
                                 rt_uint32_t block)
{
    assert(device->ops->erase_block != NULL);
    return device->ops->erase_block(device, block);
}

rt_err_t rt_mtd_nand_check_block(struct rt_mtd_nand_device *device,
                                 rt_uint32_t block)
{
    if (device->ops->check_block != NULL)
    {
        return device->ops->check_block(device, block);
    }
    return -RT_ENOSYS;
}

rt_err_t rt_mtd_nand_mark_badblock(struct rt_mtd_nand_device *device,
                                   rt_uint32_t block)
{
    if (device->ops->mark_badblock != NULL)
    {
        return device->ops->mark_badblock(device, block);
    }
    return -RT_ENOSYS;
}
#endif /* RT_USING_MTD_NAND */
