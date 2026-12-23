/* Host shim: see rtthread.h in this directory. */

#ifndef DHARA_TEST_FINSH_H_
#define DHARA_TEST_FINSH_H_

#define MSH_CMD_EXPORT(cmd, desc) \
    static const void *const msh_cmd_##cmd __attribute__((used)) = (const void *)cmd

#endif /* DHARA_TEST_FINSH_H_ */
