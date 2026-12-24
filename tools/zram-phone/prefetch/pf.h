int zrampf_state; /* the number of the CPU hotplug state, a dynamic one */
int zrampf_zs_init(void);
void zrampf_zs_exit(void);
void zrampf_prefetch(unsigned long handle, struct zs_pool *pool, size_t size,
		     bool l2);
