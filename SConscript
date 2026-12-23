from building import *

cwd = GetCurrentDir()
src = []
path = [cwd + '/include', cwd + '/rt-thread/port/include']

if GetDepend('PKG_USING_DHARA'):
    # Dhara core: map/journal/error.  The NAND layer itself comes from
    # exactly one backend (see the choice in Kconfig), because the core
    # calls the global dhara_nand_*() functions.
    src += Glob('dhara/*.c')
    src += Glob('rt-thread/port/dhara_rt_blk.c')

    if GetDepend('PKG_DHARA_USING_MTD_NAND'):
        src += Glob('rt-thread/port/dhara_rt_mtd.c')
    elif GetDepend('PKG_DHARA_USING_RAM_NAND'):
        src += Glob('rt-thread/port/dhara_rt_ram.c')
    # PKG_DHARA_USING_CUSTOM_NAND: the application provides dhara_nand_*().

    if GetDepend('PKG_DHARA_USING_ECC'):
        src += Glob('ecc/*.c')
        path += [cwd + '/ecc']

    if GetDepend('PKG_DHARA_USING_SAMPLE'):
        src += Glob('rt-thread/examples/dhara_rt_sample.c')

group = DefineGroup('dhara', src, depend=['PKG_USING_DHARA'], CPPPATH=path)

Return('group')
