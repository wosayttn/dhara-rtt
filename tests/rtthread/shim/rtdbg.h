/* Host shim: see rtthread.h in this directory. */

#ifndef DHARA_TEST_RTDBG_H_
#define DHARA_TEST_RTDBG_H_

#include <stdio.h>

#define DBG_ERROR   0
#define DBG_WARNING 1
#define DBG_INFO    2
#define DBG_LOG     3

#define LOG_E(...)  do { printf("[E/" DBG_TAG "] "); printf(__VA_ARGS__); printf("\n"); } while (0)
#define LOG_W(...)  do { printf("[W/" DBG_TAG "] "); printf(__VA_ARGS__); printf("\n"); } while (0)
#define LOG_I(...)  do { printf("[I/" DBG_TAG "] "); printf(__VA_ARGS__); printf("\n"); } while (0)
#define LOG_D(...)  do { } while (0)

#endif /* DHARA_TEST_RTDBG_H_ */
