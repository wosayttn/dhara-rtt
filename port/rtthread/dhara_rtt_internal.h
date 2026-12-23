/* Internal interface between the block device and the NAND backends. */

#ifndef DHARA_RTT_INTERNAL_H_
#define DHARA_RTT_INTERNAL_H_

#include "dhara_rtt.h"

/*
 * Like dhara_rtt_blk_register(), but the backend context is handed over
 * to the block device: backend_free(backend) is called from
 * dhara_rtt_blk_unregister(), and also on registration failure after
 * this function has taken ownership.  backend may be RT_NULL.
 */
rt_err_t dhara_rtt_blk_register_backend(struct dhara_rtt_device *dev,
                                        const char *name,
                                        const struct dhara_nand *nand,
                                        rt_uint8_t gc_ratio,
                                        void *backend,
                                        void (*backend_free)(void *backend));

/* Non-zero when value is a power of two. */
rt_inline rt_bool_t dhara_rtt_is_pow2(rt_uint32_t value)
{
    return (value != 0) && ((value & (value - 1)) == 0);
}

/* Base-2 logarithm of a power-of-two value. */
rt_inline rt_uint8_t dhara_rtt_log2(rt_uint32_t value)
{
    rt_uint8_t result = 0;

    while ((1u << result) < value)
    {
        result++;
    }
    return result;
}

#endif /* DHARA_RTT_INTERNAL_H_ */
