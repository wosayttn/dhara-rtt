#!/usr/bin/env python3
"""Check SConscript source selection without SCons or RT-Thread.

Executes the repository SConscript with a stub `building` module for
each backend/ECC/sample combination and asserts the exact source set,
so a backend can never silently drop out of (or leak into) the build.
"""

import glob
import os
import sys
import types

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", ".."))


def run_sconscript(depends):
    captured = {}

    building = types.ModuleType("building")

    def get_current_dir():
        return ROOT

    def glob_(pattern):
        return sorted(
            os.path.relpath(p, ROOT) for p in glob.glob(os.path.join(ROOT, pattern))
        )

    def get_depend(name):
        return name in depends

    def define_group(name, src, depend=None, CPPPATH=None):
        captured["name"] = name
        captured["src"] = sorted(src)
        captured["depend"] = depend
        captured["cpppath"] = CPPPATH
        return captured

    def return_(value):
        return value

    building.GetCurrentDir = get_current_dir
    building.Glob = glob_
    building.GetDepend = get_depend
    building.DefineGroup = define_group
    building.Return = return_
    building.__all__ = [
        "GetCurrentDir",
        "Glob",
        "GetDepend",
        "DefineGroup",
        "Return",
    ]
    sys.modules["building"] = building

    with open(os.path.join(ROOT, "SConscript")) as f:
        code = compile(f.read(), "SConscript", "exec")
    exec(code, {"__name__": "sconscript_under_test"})
    return captured


CORE = ["dhara/error.c", "dhara/journal.c", "dhara/map.c",
        "rt-thread/port/dhara_rt_blk.c"]
ECC = ["ecc/bch.c", "ecc/crc32.c", "ecc/gf13.c", "ecc/hamming.c"]


def check(label, depends, expect_src, expect_ecc_path=False):
    group = run_sconscript(set(depends))
    assert group["name"] == "dhara", (label, group)
    assert group["depend"] == ["PKG_USING_DHARA"], (label, group)
    assert group["src"] == sorted(expect_src), (
        label,
        group["src"],
        sorted(expect_src),
    )
    assert os.path.join(ROOT, "include") in group["cpppath"], (label, group)
    assert os.path.join(ROOT, "rt-thread/port/include") in group["cpppath"], (
        label,
        group,
    )
    assert (os.path.join(ROOT, "ecc") in group["cpppath"]) == expect_ecc_path, (
        label,
        group,
    )
    print("sconscript %-28s OK (%d sources)" % (label, len(group["src"])))


def main():
    check("disabled", [], [])
    check(
        "mtd",
        ["PKG_USING_DHARA", "PKG_DHARA_USING_MTD_NAND"],
        CORE + ["rt-thread/port/dhara_rt_mtd.c"],
    )
    check(
        "ram",
        ["PKG_USING_DHARA", "PKG_DHARA_USING_RAM_NAND"],
        CORE + ["rt-thread/port/dhara_rt_ram.c"],
    )
    check(
        "custom",
        ["PKG_USING_DHARA", "PKG_DHARA_USING_CUSTOM_NAND"],
        CORE,
    )
    check(
        "custom+ecc+sample",
        [
            "PKG_USING_DHARA",
            "PKG_DHARA_USING_CUSTOM_NAND",
            "PKG_DHARA_USING_ECC",
            "PKG_DHARA_USING_SAMPLE",
        ],
        CORE + ECC + ["rt-thread/examples/dhara_rt_sample.c"],
        expect_ecc_path=True,
    )
    print("check_sconscript: PASS")


if __name__ == "__main__":
    main()
