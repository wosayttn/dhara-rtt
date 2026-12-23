from building import *

cwd = GetCurrentDir()
src = []
path = [cwd + '/include', cwd + '/port/rtthread/include']

if GetDepend('PKG_USING_DHARA'):
    # Dhara core: map/journal/error.  The NAND layer itself comes from
    # exactly one backend (see the choice in Kconfig), because the core
    # calls the global dhara_nand_*() functions.
    src += Glob('dhara/*.c')
    src += Glob('port/rtthread/dhara_rtt_blk.c')

    if GetDepend('PKG_DHARA_USING_MTD_NAND'):
        src += Glob('port/rtthread/dhara_rtt_mtd.c')
    elif GetDepend('PKG_DHARA_USING_RAM_NAND'):
        src += Glob('port/rtthread/dhara_rtt_ram.c')
    # PKG_DHARA_USING_CUSTOM_NAND: the application provides dhara_nand_*().

    if GetDepend('PKG_DHARA_USING_ECC'):
        src += Glob('ecc/*.c')
        path += [cwd + '/ecc']

    if GetDepend('PKG_DHARA_USING_SAMPLE'):
        src += Glob('examples/dhara_rtt_sample.c')

group = DefineGroup('dhara', src, depend=['PKG_USING_DHARA'], CPPPATH=path)

Return('group')
