/*
 * Minimal host shim of the RT-Thread API surface used by the Dhara
 * port, so the port can be compiled and exercised on a development
 * machine without an RT-Thread tree.  This is test scaffolding only;
 * it is not part of the package build.
 */

#ifndef DHARA_TEST_RTTHREAD_H_
#define DHARA_TEST_RTTHREAD_H_

#include <stdint.h>
#include <stddef.h>
#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#include <assert.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef int32_t rt_err_t;
typedef int64_t rt_off_t;
typedef size_t rt_size_t;
typedef int64_t rt_ssize_t;
typedef uint8_t rt_uint8_t;
typedef uint16_t rt_uint16_t;
typedef uint32_t rt_uint32_t;
typedef uint64_t rt_uint64_t;
typedef int rt_bool_t;

#define RT_TRUE     1
#define RT_FALSE    0
#define RT_NULL     NULL

#define RT_EOK      0
#define RT_ERROR    1
#define RT_ETIMEOUT 2
#define RT_EFULL    3
#define RT_EEMPTY   4
#define RT_ENOMEM   5
#define RT_ENOSYS   6
#define RT_EBUSY    7
#define RT_EIO      8
#define RT_EINTR    9
#define RT_EINVAL   10
#define RT_ENOENT   11

#define RT_WAITING_FOREVER  (-1)
#define RT_IPC_FLAG_FIFO    0x00

#define rt_inline           static inline
#define RT_ASSERT(x)        assert(x)
#define RT_UNUSED(x)        ((void)(x))
#define RT_CONTAINER_OF(ptr, type, member) \
    ((type *)((char *)(ptr) - offsetof(type, member)))

#define rt_malloc   malloc
#define rt_free     free
#define rt_memset   memset
#define rt_memcpy   memcpy
#define rt_strcmp   strcmp
#define rt_kprintf  printf

struct rt_mutex
{
    int locked;
};
typedef struct rt_mutex *rt_mutex_t;

rt_mutex_t rt_mutex_create(const char *name, rt_uint8_t flag);
rt_err_t rt_mutex_delete(rt_mutex_t mutex);
rt_err_t rt_mutex_take(rt_mutex_t mutex, int32_t timeout);
rt_err_t rt_mutex_release(rt_mutex_t mutex);

/* Device framework subset. */

enum rt_device_class_type
{
    RT_Device_Class_Char = 0,
    RT_Device_Class_Block,
    RT_Device_Class_MTD
};

#define RT_DEVICE_FLAG_RDWR         0x003
#define RT_DEVICE_FLAG_STANDALONE   0x010

#define RT_DEVICE_CTRL_BASE(type)   (0x10)
#define RT_DEVICE_CTRL_BLK_GETGEOME     (RT_DEVICE_CTRL_BASE(Block) + 1)
#define RT_DEVICE_CTRL_BLK_SYNC         (RT_DEVICE_CTRL_BASE(Block) + 2)
#define RT_DEVICE_CTRL_BLK_ERASE        (RT_DEVICE_CTRL_BASE(Block) + 3)
#define RT_DEVICE_CTRL_BLK_AUTOREFRESH  (RT_DEVICE_CTRL_BASE(Block) + 4)
#define RT_DEVICE_CTRL_BLK_PARTITION    (RT_DEVICE_CTRL_BASE(Block) + 5)

struct rt_object
{
    char name[32];
};

struct rt_device;
typedef struct rt_device *rt_device_t;

#ifndef DHARA_TEST_LEGACY_OPS
#define RT_USING_DEVICE_OPS
struct rt_device_ops
{
    rt_err_t (*init)(rt_device_t dev);
    rt_err_t (*open)(rt_device_t dev, rt_uint16_t oflag);
    rt_err_t (*close)(rt_device_t dev);
    rt_ssize_t (*read)(rt_device_t dev, rt_off_t pos, void *buffer,
                       rt_size_t size);
    rt_ssize_t (*write)(rt_device_t dev, rt_off_t pos, const void *buffer,
                        rt_size_t size);
    rt_err_t (*control)(rt_device_t dev, int cmd, void *args);
};
#endif

struct rt_device
{
    struct rt_object parent;
    enum rt_device_class_type type;
    rt_uint16_t flag;
    rt_uint16_t open_flag;
    rt_uint8_t ref_count;
    rt_uint8_t device_id;
    rt_err_t (*rx_indicate)(rt_device_t dev, rt_size_t size);
    rt_err_t (*tx_complete)(rt_device_t dev, void *buffer);
#ifdef RT_USING_DEVICE_OPS
    const struct rt_device_ops *ops;
#else
    rt_err_t (*init)(rt_device_t dev);
    rt_err_t (*open)(rt_device_t dev, rt_uint16_t oflag);
    rt_err_t (*close)(rt_device_t dev);
    rt_ssize_t (*read)(rt_device_t dev, rt_off_t pos, void *buffer,
                       rt_size_t size);
    rt_ssize_t (*write)(rt_device_t dev, rt_off_t pos, const void *buffer,
                        rt_size_t size);
    rt_err_t (*control)(rt_device_t dev, int cmd, void *args);
#endif
    void *user_data;
};

rt_err_t rt_device_register(rt_device_t dev, const char *name,
                            rt_uint16_t flags);
rt_err_t rt_device_unregister(rt_device_t dev);
rt_device_t rt_device_find(const char *name);
rt_err_t rt_device_open(rt_device_t dev, rt_uint16_t oflag);
rt_err_t rt_device_close(rt_device_t dev);
rt_ssize_t rt_device_read(rt_device_t dev, rt_off_t pos, void *buffer,
                          rt_size_t size);
rt_ssize_t rt_device_write(rt_device_t dev, rt_off_t pos, const void *buffer,
                           rt_size_t size);
rt_err_t rt_device_control(rt_device_t dev, int cmd, void *args);

#ifdef __cplusplus
}
#endif

#endif /* DHARA_TEST_RTTHREAD_H_ */
