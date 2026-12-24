/*
 * EXPERIMENT: what is prefetched before a page is decompressed: 32 its own compressed data, 4 those of the
 * next page of the same bio, 16 those of the next index, a guess that reads are sequential, all three as in
 * ../../zram-vm/zram-prefetch-sg.patch. 64 into the L2 cache instead of the L1. zrampf_more is one global:
 * the test reads with one thread.
 */
static int zrampf_pf;
module_param_named(pf, zrampf_pf, int, 0644);
static bool zrampf_more;

static void zrampf_slots(struct zram *zram, u32 index)
{
	int what = READ_ONCE(zrampf_pf);
	struct zram_entry *entry;

	if (what & 32)
		zrampf_prefetch(zram_entry_handle(zram,
						  zram_get_entry(zram, index)),
				zram->mem_pool, zram_get_obj_size(zram, index),
				what & 64);
	if (!((what & 16) || ((what & 4) && zrampf_more)))
		return;
	index++;
	if (index >= zram->disksize >> PAGE_SHIFT ||
	    !zram_slot_trylock(zram, index))
		return;
	entry = zram_get_entry(zram, index);
	if (entry && !zram_test_flag(zram, index, ZRAM_SAME))
		zrampf_prefetch(zram_entry_handle(zram, entry), zram->mem_pool,
				zram_get_obj_size(zram, index), what & 64);
	zram_slot_unlock(zram, index);
}
