
static void zrampf_lines(const char *p, size_t n, bool l2)
{
	const char *end = p + n;

	/* 64, not L1_CACHE_BYTES, which is 128 in 4.14, the cores have 64 */
	for (p = (const char *)((unsigned long)p & ~63UL); p < end; p += 64)
		if (l2)
			asm volatile("prfm pldl2keep, %a0" : : "p"(p));
		else
			asm volatile("prfm pldl1keep, %a0" : : "p"(p));
}

/* EXPERIMENT: prefetch an object without mapping it, zs_map_object() copies one that is in two pages */
void zrampf_prefetch(unsigned long handle, struct zs_pool *pool, size_t size,
		     bool l2)
{
	unsigned long obj, off;
	unsigned int obj_idx, class_idx;
	enum fullness_group fg;
	struct page *page;
	size_t n;

	pin_tag(handle);
	obj = handle_to_obj(handle);
	obj_to_location(obj, &page, &obj_idx);
	get_zspage_mapping(get_zspage(page), &class_idx, &fg);
	off = (pool->size_class[class_idx]->size * obj_idx) & ~PAGE_MASK;
	if (!PageHugeObject(page))
		size += ZS_HANDLE_SIZE;
	n = min_t(size_t, size, PAGE_SIZE - off);
	zrampf_lines((char *)page_address(page) + off, n, l2);
	if (n < size)
		zrampf_lines(page_address(get_next_page(page)), size - n, l2);
	unpin_tag(handle);
}
