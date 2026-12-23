/*
 * Host shim of RT-Thread's drivers/mtd_nand.h: declarations only,
 * matching the upstream API the Dhara MTD backend is written against.
 */

#ifndef DHARA_TEST_MTD_NAND_H_
#define DHARA_TEST_MTD_NAND_H_

#include <rtthread.h>

#define RT_MTD_NAND_DEVICE(device)  ((struct rt_mtd_nand_device *)(device))

#define RT_MTD_EOK          0
#define RT_MTD_EECC         101
#define RT_MTD_EBUSY        102
#define RT_MTD_EIO          103
#define RT_MTD_ENOMEM       104
#define RT_MTD_ESRC         105
#define RT_MTD_EECC_CORRECT 106

struct rt_mtd_nand_driver_ops;

struct rt_mtd_nand_device
{
    struct rt_device parent;

    rt_uint16_t page_size;
    rt_uint16_t oob_size;
    rt_uint16_t oob_free;
    rt_uint16_t plane_num;

    rt_uint32_t pages_per_block;
    rt_uint16_t block_total;

    rt_uint32_t block_start;
    rt_uint32_t block_end;

    const struct rt_mtd_nand_driver_ops *ops;
    void *priv;
};
typedef struct rt_mtd_nand_device *rt_mtd_nand_t;

struct rt_mtd_nand_driver_ops
{
    rt_err_t (*read_id)(struct rt_mtd_nand_device *device);
    rt_err_t (*read_page)(struct rt_mtd_nand_device *device,
                          rt_off_t page,
                          rt_uint8_t *data, rt_uint32_t data_len,
                          rt_uint8_t *spare, rt_uint32_t spare_len);
    rt_err_t (*write_page)(struct rt_mtd_nand_device *device,
                           rt_off_t page,
                           const rt_uint8_t *data, rt_uint32_t data_len,
                           const rt_uint8_t *spare, rt_uint32_t spare_len);
    rt_err_t (*move_page)(struct rt_mtd_nand_device *device,
                          rt_off_t src_page, rt_off_t dst_page);
    rt_err_t (*erase_block)(struct rt_mtd_nand_device *device,
                            rt_uint32_t block);
    rt_err_t (*check_block)(struct rt_mtd_nand_device *device,
                            rt_uint32_t block);
    rt_err_t (*mark_badblock)(struct rt_mtd_nand_device *device,
                              rt_uint32_t block);
};

rt_err_t rt_mtd_nand_register_device(const char *name,
                                     struct rt_mtd_nand_device *device);
rt_err_t rt_mtd_nand_read(struct rt_mtd_nand_device *device, rt_off_t page,
                          rt_uint8_t *data, rt_uint32_t data_len,
                          rt_uint8_t *spare, rt_uint32_t spare_len);
rt_err_t rt_mtd_nand_write(struct rt_mtd_nand_device *device, rt_off_t page,
                           const rt_uint8_t *data, rt_uint32_t data_len,
                           const rt_uint8_t *spare, rt_uint32_t spare_len);
rt_err_t rt_mtd_nand_move_page(struct rt_mtd_nand_device *device,
                               rt_off_t src_page, rt_off_t dst_page);
rt_err_t rt_mtd_nand_erase_block(struct rt_mtd_nand_device *device,
                                 rt_uint32_t block);
rt_err_t rt_mtd_nand_check_block(struct rt_mtd_nand_device *device,
                                 rt_uint32_t block);
rt_err_t rt_mtd_nand_mark_badblock(struct rt_mtd_nand_device *device,
                                   rt_uint32_t block);

#endif /* DHARA_TEST_MTD_NAND_H_ */
