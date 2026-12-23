/*
 * Dhara NAND flash translation layer: RAM-backed simulated NAND
 *
 * A singleton simulated chip for bring-up and testing without NAND
 * hardware.  It enforces the NAND rules Dhara relies on (pages are
 * programmed once, in an erased state; erase works per block) so that
 * FTL bugs show up here instead of on real flash.  Contents survive
 * block-device unregister/register to exercise resume.
 */

#include "dhara_rtt_internal.h"

#ifdef PKG_DHARA_USING_RAM_NAND

#define DBG_TAG "dhara.ram"
#define DBG_LVL DBG_INFO
#include <rtdbg.h>

#ifndef PKG_DHARA_RAM_LOG2_PAGE_SIZE
#define PKG_DHARA_RAM_LOG2_PAGE_SIZE        9
#endif
#ifndef PKG_DHARA_RAM_LOG2_PAGES_PER_BLOCK
#define PKG_DHARA_RAM_LOG2_PAGES_PER_BLOCK  5
#endif
#ifndef PKG_DHARA_RAM_NUM_BLOCKS
#define PKG_DHARA_RAM_NUM_BLOCKS            128
#endif

#define RAM_PAGE_SIZE       (1u << PKG_DHARA_RAM_LOG2_PAGE_SIZE)
#define RAM_PAGES_PER_BLOCK (1u << PKG_DHARA_RAM_LOG2_PAGES_PER_BLOCK)
#define RAM_NUM_PAGES       (PKG_DHARA_RAM_NUM_BLOCKS * RAM_PAGES_PER_BLOCK)
#define RAM_SIZE            (RAM_NUM_PAGES * RAM_PAGE_SIZE)

struct dhara_ram_context
{
    struct dhara_nand nand;
    rt_uint8_t *pages;
    rt_uint8_t *bad;        /* one byte per block */
    rt_bool_t in_use;
};

static struct dhara_ram_context ram_ctx =
{
    {
        PKG_DHARA_RAM_LOG2_PAGE_SIZE,
        PKG_DHARA_RAM_LOG2_PAGES_PER_BLOCK,
        PKG_DHARA_RAM_NUM_BLOCKS
    },
    RT_NULL,
    RT_NULL,
    RT_FALSE
};

static rt_err_t ram_ensure_allocated(void)
{
    if (ram_ctx.pages != RT_NULL)
    {
        return RT_EOK;
    }

    ram_ctx.pages = (rt_uint8_t *)rt_malloc(RAM_SIZE);
    ram_ctx.bad = (rt_uint8_t *)rt_malloc(PKG_DHARA_RAM_NUM_BLOCKS);
    if (ram_ctx.pages == RT_NULL || ram_ctx.bad == RT_NULL)
    {
        rt_free(ram_ctx.pages);
        rt_free(ram_ctx.bad);
        ram_ctx.pages = RT_NULL;
        ram_ctx.bad = RT_NULL;
        return -RT_ENOMEM;
    }

    rt_memset(ram_ctx.pages, 0xff, RAM_SIZE);
    rt_memset(ram_ctx.bad, 0, PKG_DHARA_RAM_NUM_BLOCKS);
    LOG_I("simulated NAND: %u blocks x %u pages x %u bytes",
          PKG_DHARA_RAM_NUM_BLOCKS, RAM_PAGES_PER_BLOCK, RAM_PAGE_SIZE);
    return RT_EOK;
}

int dhara_nand_is_bad(const struct dhara_nand *n, dhara_block_t block)
{
    RT_UNUSED(n);
    if (block >= PKG_DHARA_RAM_NUM_BLOCKS || ram_ctx.bad == RT_NULL)
    {
        return 1;
    }
    return ram_ctx.bad[block] != 0;
}

void dhara_nand_mark_bad(const struct dhara_nand *n, dhara_block_t block)
{
    RT_UNUSED(n);
    if (block < PKG_DHARA_RAM_NUM_BLOCKS && ram_ctx.bad != RT_NULL)
    {
        ram_ctx.bad[block] = 1;
    }
}

int dhara_nand_erase(const struct dhara_nand *n, dhara_block_t block,
                     dhara_error_t *err)
{
    RT_UNUSED(n);
    if (block >= PKG_DHARA_RAM_NUM_BLOCKS || ram_ctx.pages == RT_NULL ||
        ram_ctx.bad[block])
    {
        dhara_set_error(err, DHARA_E_BAD_BLOCK);
        return -1;
    }
    rt_memset(ram_ctx.pages + (rt_size_t)block * RAM_PAGES_PER_BLOCK *
              RAM_PAGE_SIZE, 0xff, RAM_PAGES_PER_BLOCK * RAM_PAGE_SIZE);
    return 0;
}

int dhara_nand_is_free(const struct dhara_nand *n, dhara_page_t page)
{
    const rt_uint8_t *data;
    rt_uint32_t i;

    RT_UNUSED(n);
    if (page >= RAM_NUM_PAGES || ram_ctx.pages == RT_NULL)
    {
        return 0;
    }
    data = ram_ctx.pages + (rt_size_t)page * RAM_PAGE_SIZE;
    for (i = 0; i < RAM_PAGE_SIZE; i++)
    {
        if (data[i] != 0xff)
        {
            return 0;
        }
    }
    return 1;
}

int dhara_nand_prog(const struct dhara_nand *n, dhara_page_t page,
                    const uint8_t *data, dhara_error_t *err)
{
    dhara_block_t block = page >> PKG_DHARA_RAM_LOG2_PAGES_PER_BLOCK;

    if (page >= RAM_NUM_PAGES || ram_ctx.pages == RT_NULL ||
        ram_ctx.bad[block] || !dhara_nand_is_free(n, page))
    {
        dhara_set_error(err, DHARA_E_BAD_BLOCK);
        return -1;
    }
    rt_memcpy(ram_ctx.pages + (rt_size_t)page * RAM_PAGE_SIZE, data,
              RAM_PAGE_SIZE);
    return 0;
}

int dhara_nand_read(const struct dhara_nand *n, dhara_page_t page,
                    size_t offset, size_t length, uint8_t *data,
                    dhara_error_t *err)
{
    RT_UNUSED(n);
    if (page >= RAM_NUM_PAGES || ram_ctx.pages == RT_NULL ||
        offset > RAM_PAGE_SIZE || length > RAM_PAGE_SIZE - offset)
    {
        dhara_set_error(err, DHARA_E_ECC);
        return -1;
    }
    rt_memcpy(data, ram_ctx.pages + (rt_size_t)page * RAM_PAGE_SIZE + offset,
              length);
    return 0;
}

int dhara_nand_copy(const struct dhara_nand *n, dhara_page_t src,
                    dhara_page_t dst, dhara_error_t *err)
{
    rt_uint8_t *buffer;
    int result;

    buffer = (rt_uint8_t *)rt_malloc(RAM_PAGE_SIZE);
    if (buffer == RT_NULL)
    {
        dhara_set_error(err, DHARA_E_BAD_BLOCK);
        return -1;
    }
    result = dhara_nand_read(n, src, 0, RAM_PAGE_SIZE, buffer, err);
    if (result == 0)
    {
        result = dhara_nand_prog(n, dst, buffer, err);
    }
    rt_free(buffer);
    return result;
}

static void ram_release(void *backend)
{
    RT_UNUSED(backend);
    /* Contents intentionally survive for resume testing. */
    ram_ctx.in_use = RT_FALSE;
}

rt_err_t dhara_rtt_ram_register(struct dhara_rtt_device *dev,
                                const char *blk_name,
                                rt_uint8_t gc_ratio)
{
    rt_err_t result = ram_ensure_allocated();

    if (result != RT_EOK)
    {
        return result;
    }
    if (ram_ctx.in_use)
    {
        return -RT_EBUSY;
    }

    ram_ctx.in_use = RT_TRUE;
    result = dhara_rtt_blk_register_backend(dev, blk_name, &ram_ctx.nand,
                                            gc_ratio, &ram_ctx, ram_release);
    if (result != RT_EOK)
    {
        ram_ctx.in_use = RT_FALSE;
    }
    return result;
}

void dhara_rtt_ram_erase_all(void)
{
    if (ram_ctx.in_use)
    {
        LOG_E("refusing to erase the simulated NAND while it is in use");
        return;
    }
    if (ram_ensure_allocated() != RT_EOK)
    {
        return;
    }
    rt_memset(ram_ctx.pages, 0xff, RAM_SIZE);
    rt_memset(ram_ctx.bad, 0, PKG_DHARA_RAM_NUM_BLOCKS);
}

rt_err_t dhara_rtt_ram_inject_bad(rt_uint32_t block)
{
    rt_err_t result = ram_ensure_allocated();

    if (result != RT_EOK)
    {
        return result;
    }
    if (ram_ctx.in_use || block >= PKG_DHARA_RAM_NUM_BLOCKS)
    {
        return -RT_EINVAL;
    }
    ram_ctx.bad[block] = 1;
    return RT_EOK;
}

#endif /* PKG_DHARA_USING_RAM_NAND */
