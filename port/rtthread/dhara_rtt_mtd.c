/*
 * Dhara NAND flash translation layer: RT-Thread MTD NAND backend
 *
 * Implements the dhara_nand_*() interface on top of an RT-Thread
 * rt_mtd_nand_device.  The contract expected from the MTD driver is
 * documented in README.md ("MTD NAND backend contract").
 */

#include "dhara_rtt_internal.h"

#ifdef PKG_DHARA_USING_MTD_NAND

#include <drivers/mtd_nand.h>

#define DBG_TAG "dhara.mtd"
#define DBG_LVL DBG_INFO
#include <rtdbg.h>

struct dhara_mtd_context
{
    struct dhara_nand nand;
    struct rt_mtd_nand_device *mtd;
    rt_uint32_t start_block;    /* absolute block of Dhara block 0 */
    rt_uint8_t *scratch;        /* one page, for read/is_free/copy */
};

static struct dhara_mtd_context *context_of(const struct dhara_nand *n)
{
    return RT_CONTAINER_OF(n, struct dhara_mtd_context, nand);
}

static rt_uint32_t page_size_of(const struct dhara_mtd_context *ctx)
{
    return 1u << ctx->nand.log2_page_size;
}

static rt_off_t absolute_page(const struct dhara_mtd_context *ctx,
                              dhara_page_t page)
{
    return (rt_off_t)(((rt_uint64_t)ctx->start_block << ctx->nand.log2_ppb) +
                      page);
}

int dhara_nand_is_bad(const struct dhara_nand *n, dhara_block_t block)
{
    struct dhara_mtd_context *ctx = context_of(n);
    rt_err_t result;

    if (block >= n->num_blocks)
    {
        return 1;
    }

    /*
     * Convention used by RT-Thread MTD NAND drivers: check_block
     * returns RT_EOK for a good block and an error for a bad one.
     * Drivers without check_block get -RT_ENOSYS from the wrapper;
     * factory bad blocks are then only discovered through erase/prog
     * failures, which Dhara also handles, just less efficiently.
     */
    result = rt_mtd_nand_check_block(ctx->mtd, ctx->start_block + block);
    if (result == RT_EOK || result == -RT_ENOSYS)
    {
        return 0;
    }
    return 1;
}

void dhara_nand_mark_bad(const struct dhara_nand *n, dhara_block_t block)
{
    struct dhara_mtd_context *ctx = context_of(n);

    if (block < n->num_blocks)
    {
        (void)rt_mtd_nand_mark_badblock(ctx->mtd, ctx->start_block + block);
    }
}

int dhara_nand_erase(const struct dhara_nand *n, dhara_block_t block,
                     dhara_error_t *err)
{
    struct dhara_mtd_context *ctx = context_of(n);

    if (block >= n->num_blocks ||
        rt_mtd_nand_erase_block(ctx->mtd, ctx->start_block + block) != RT_EOK)
    {
        dhara_set_error(err, DHARA_E_BAD_BLOCK);
        return -1;
    }
    return 0;
}

int dhara_nand_prog(const struct dhara_nand *n, dhara_page_t page,
                    const uint8_t *data, dhara_error_t *err)
{
    struct dhara_mtd_context *ctx = context_of(n);

    /*
     * The whole page is programmed in one call with no spare area:
     * ECC generation and OOB layout belong to the MTD driver.
     */
    if (page >= (n->num_blocks << n->log2_ppb) ||
        rt_mtd_nand_write(ctx->mtd, absolute_page(ctx, page), data,
                          page_size_of(ctx), RT_NULL, 0) != RT_EOK)
    {
        dhara_set_error(err, DHARA_E_BAD_BLOCK);
        return -1;
    }
    return 0;
}

int dhara_nand_is_free(const struct dhara_nand *n, dhara_page_t page)
{
    struct dhara_mtd_context *ctx = context_of(n);
    rt_uint32_t i;
    rt_uint32_t size = page_size_of(ctx);

    if (page >= (n->num_blocks << n->log2_ppb))
    {
        return 0;
    }

    /*
     * Some controllers report an ECC error for a fully erased page.
     * The page content decides: all-0xff means free, whatever the ECC
     * status was.  Pre-fill with 0x00 so a driver that fails without
     * touching the buffer cannot fake an erased page.
     */
    rt_memset(ctx->scratch, 0x00, size);
    (void)rt_mtd_nand_read(ctx->mtd, absolute_page(ctx, page),
                           ctx->scratch, size, RT_NULL, 0);
    for (i = 0; i < size; i++)
    {
        if (ctx->scratch[i] != 0xff)
        {
            return 0;
        }
    }
    return 1;
}

int dhara_nand_read(const struct dhara_nand *n, dhara_page_t page,
                    size_t offset, size_t length, uint8_t *data,
                    dhara_error_t *err)
{
    struct dhara_mtd_context *ctx = context_of(n);
    rt_uint32_t size = page_size_of(ctx);
    rt_err_t result;

    if (page >= (n->num_blocks << n->log2_ppb) ||
        offset > size || length > size - offset)
    {
        dhara_set_error(err, DHARA_E_ECC);
        return -1;
    }

    /*
     * Always read the full page so the driver's ECC covers the whole
     * page even for partial reads, as Dhara requires.
     */
    result = rt_mtd_nand_read(ctx->mtd, absolute_page(ctx, page),
                              ctx->scratch, size, RT_NULL, 0);
    if (result != RT_EOK && result != RT_MTD_EECC_CORRECT)
    {
        dhara_set_error(err, DHARA_E_ECC);
        return -1;
    }

    rt_memcpy(data, ctx->scratch + offset, length);
    return 0;
}

int dhara_nand_copy(const struct dhara_nand *n, dhara_page_t src,
                    dhara_page_t dst, dhara_error_t *err)
{
    struct dhara_mtd_context *ctx = context_of(n);

    if (ctx->mtd->ops->move_page != RT_NULL)
    {
        if (rt_mtd_nand_move_page(ctx->mtd, absolute_page(ctx, src),
                                  absolute_page(ctx, dst)) != RT_EOK)
        {
            dhara_set_error(err, DHARA_E_BAD_BLOCK);
            return -1;
        }
        return 0;
    }

    /* No internal copy: read through the scratch page and reprogram. */
    if (dhara_nand_read(n, src, 0, page_size_of(ctx), ctx->scratch, err) < 0)
    {
        return -1;
    }
    return dhara_nand_prog(n, dst, ctx->scratch, err);
}

static void mtd_context_free(void *backend)
{
    struct dhara_mtd_context *ctx = (struct dhara_mtd_context *)backend;

    if (ctx != RT_NULL)
    {
        rt_free(ctx->scratch);
        rt_free(ctx);
    }
}

rt_err_t dhara_rtt_mtd_register_range(struct dhara_rtt_device *dev,
                                      const char *blk_name,
                                      const char *mtd_name,
                                      rt_uint32_t start_block,
                                      rt_uint32_t block_count,
                                      rt_uint8_t gc_ratio)
{
    struct rt_mtd_nand_device *mtd;
    struct dhara_mtd_context *ctx;

    if (dev == RT_NULL || blk_name == RT_NULL || mtd_name == RT_NULL ||
        block_count == 0)
    {
        return -RT_EINVAL;
    }

    mtd = RT_MTD_NAND_DEVICE(rt_device_find(mtd_name));
    if (mtd == RT_NULL)
    {
        LOG_E("MTD NAND device %s not found", mtd_name);
        return -RT_ENOENT;
    }
    if (mtd->ops == RT_NULL || mtd->ops->read_page == RT_NULL ||
        mtd->ops->write_page == RT_NULL || mtd->ops->erase_block == RT_NULL)
    {
        LOG_E("%s: MTD driver lacks read_page/write_page/erase_block",
              mtd_name);
        return -RT_ENOSYS;
    }
    if (!dhara_rtt_is_pow2(mtd->page_size) || mtd->page_size < 256 ||
        !dhara_rtt_is_pow2(mtd->pages_per_block) ||
        (mtd->block_total != 0 &&
         start_block + block_count > mtd->block_total))
    {
        LOG_E("%s: unsupported geometry page %u, ppb %u, range %u+%u/%u",
              mtd_name, mtd->page_size, mtd->pages_per_block,
              start_block, block_count, mtd->block_total);
        return -RT_EINVAL;
    }

    ctx = (struct dhara_mtd_context *)rt_malloc(sizeof(*ctx));
    if (ctx == RT_NULL)
    {
        return -RT_ENOMEM;
    }
    rt_memset(ctx, 0, sizeof(*ctx));
    ctx->scratch = (rt_uint8_t *)rt_malloc(mtd->page_size);
    if (ctx->scratch == RT_NULL)
    {
        rt_free(ctx);
        return -RT_ENOMEM;
    }

    ctx->mtd = mtd;
    ctx->start_block = start_block;
    ctx->nand.log2_page_size = dhara_rtt_log2(mtd->page_size);
    ctx->nand.log2_ppb = dhara_rtt_log2(mtd->pages_per_block);
    ctx->nand.num_blocks = block_count;

    return dhara_rtt_blk_register_backend(dev, blk_name, &ctx->nand,
                                          gc_ratio, ctx, mtd_context_free);
}

rt_err_t dhara_rtt_mtd_register(struct dhara_rtt_device *dev,
                                const char *blk_name,
                                const char *mtd_name,
                                rt_uint8_t gc_ratio)
{
    struct rt_mtd_nand_device *mtd;
    rt_uint32_t start_block;
    rt_uint32_t block_count;

    if (mtd_name == RT_NULL)
    {
        return -RT_EINVAL;
    }
    mtd = RT_MTD_NAND_DEVICE(rt_device_find(mtd_name));
    if (mtd == RT_NULL)
    {
        LOG_E("MTD NAND device %s not found", mtd_name);
        return -RT_ENOENT;
    }

    if (mtd->block_end > mtd->block_start)
    {
        start_block = mtd->block_start;
        block_count = mtd->block_end - mtd->block_start;
    }
    else
    {
        start_block = 0;
        block_count = mtd->block_total;
    }

    return dhara_rtt_mtd_register_range(dev, blk_name, mtd_name,
                                        start_block, block_count, gc_ratio);
}

#endif /* PKG_DHARA_USING_MTD_NAND */
