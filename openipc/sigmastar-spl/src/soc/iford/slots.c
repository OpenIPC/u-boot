/* SPDX-License-Identifier: GPL-2.0-or-later */
#include "../ifliegen/slots.c"

static int other;

/* the first slot has the active copy of a partition, the others have its backup */
static int slot_find(struct extent *e, int copy)
{
	int err = nor_store.find(e, copy);

	if (err || copy >= 0 || !other || e->backup == e->copy)
		return err;
	return nor_store.find(e, e->backup);
}

const struct store *slots_store(void)
{
	static struct store store;
	const char *s;

	memset((void *)ENV_NEW, 0, ENV_SIZE);
	slots_select(&nor_store);
	s = env_get("slot_select");
	other = s && *s > '0' && *s < '0' + SLOTS_MAX;
	store = nor_store;
	store.find = slot_find;
	return &store;
}
