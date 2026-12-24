"""change.py <dir>: turns copies of 4.14's zram and zsmalloc into the module zrampf, see build.sh"""
import re
import sys

d = sys.argv[1] + "/"


def edit(name, subs):
    s = open(d + name).read()
    for old, new, n in subs:
        got = s.count(old)
        if got != n:
            sys.exit(f"{name}: {old!r} {got} times, not {n}")
        s = s.replace(old, new)
    open(d + name, "w").write(s)


STATE = "extern int zrampf_state;\n"
edit("zcomp.c", [("CPUHP_ZCOMP_PREPARE", "zrampf_state", 2), ('#include "zcomp.h"', '#include "zcomp.h"\n' + STATE, 1)])
edit(
    "zram_drv.c",
    [
        ("cpuhp_setup_state_multi(CPUHP_ZCOMP_PREPARE", "cpuhp_setup_state_multi(CPUHP_BP_PREPARE_DYN", 1),
        ("CPUHP_ZCOMP_PREPARE", "zrampf_state", 3),
        ('"block/zram:prepare"', '"block/zrampf:prepare"', 1),
        # the dynamic state's number is the return value
        ("	if (ret < 0)\n		return ret;\n\n	ret = class_register", "	if (ret < 0)\n		return ret;\n	zrampf_state = ret;\n	ret = zrampf_zs_init();\n	if (ret) {\n		cpuhp_remove_multi_state(zrampf_state);\n		return ret;\n	}\n\n	ret = class_register", 1),
        ('"zram%d"', '"zrampf%d"', 1),
        ('"zram-control"', '"zrampf-control"', 1),
        ('register_blkdev(0, "zram")', 'register_blkdev(0, "zrampf")', 1),
        ('unregister_blkdev(zram_major, "zram")', 'unregister_blkdev(zram_major, "zrampf")', 1),
        ('debugfs_create_dir("zram"', 'debugfs_create_dir("zrampf"', 1),
        ("static void __exit zram_exit(void)\n{\n	destroy_devices();\n", "static void __exit zram_exit(void)\n{\n	destroy_devices();\n	zrampf_zs_exit();\n", 1),
        ('#include "zram_drv.h"\n', '#include "zram_drv.h"\n' + open(sys.argv[0].rsplit("/", 1)[0] + "/pf.h").read(), 1),
        # the prefetch, before the page's own data are mapped
        ("	size = zram_get_obj_size(zram, index);\n\n	src = zs_map_object(", "	size = zram_get_obj_size(zram, index);\n	zrampf_slots(zram, index);\n\n	src = zs_map_object(", 1),
        ("			if (zram_bvec_rw(zram, &bv, index, offset,", "			zrampf_more = iter.bi_size > bvec.bv_len || unwritten > bv.bv_len;\n			if (zram_bvec_rw(zram, &bv, index, offset,", 1),
        ("static int __zram_bvec_read(struct zram *zram, struct page *page, u32 index,", open(sys.argv[0].rsplit("/", 1)[0] + "/pf.c").read() + "\nstatic int __zram_bvec_read(struct zram *zram, struct page *page, u32 index,", 1),
    ],
)
s = open(d + "zsmalloc.c").read()
s = re.sub(r"EXPORT_SYMBOL_GPL\(.*?\);\n", "", s)
s = re.sub(r"\nmodule_init\(zs_init\);\nmodule_exit\(zs_exit\);\n", "\n", s)
s = re.sub(r"\nMODULE_\w+\(.*?\);", "", s)
assert s.count("static int __init zs_init(void)") == 1 and s.count("static void __exit zs_exit(void)") == 1
s = s.replace("static int __init zs_init(void)", "int __init zrampf_zs_init(void)").replace("static void __exit zs_exit(void)", "void zrampf_zs_exit(void)")
s = s.replace("#include <linux/pagemap.h>\n", "#include <linux/pagemap.h>\n#include <linux/prefetch.h>\n#undef CONFIG_ZPOOL\nstatic int zs_state;\n", 1)
# not CPUHP_BP_PREPARE_DYN: 4.14 does not call the startup function of such a state for the running CPUs
s = s.replace("cpuhp_setup_state(CPUHP_MM_ZS_PREPARE, \"mm/zsmalloc:prepare\"", "cpuhp_setup_state(CPUHP_AP_ONLINE_DYN, \"mm/zrampf:online\"")
s = s.replace("CPUHP_MM_ZS_PREPARE", "zs_state")
old = "zs_cpu_prepare, zs_cpu_dead);\n	if (ret)\n"
assert s.count(old) == 1
s = s.replace(old, "zs_cpu_prepare, zs_cpu_dead);\n	zs_state = ret;\n	if (ret < 0)\n")
s += open(sys.argv[0].rsplit("/", 1)[0] + "/pfzs.c").read()
open(d + "zsmalloc.c", "w").write(s)
