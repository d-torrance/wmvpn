/* wmvpn - GlobalProtect VPN frontend as a Window Maker dockapp
 * Copyright (C) 2026 Doug Torrance <dtorrance9@gatech.edu>
 *
 * This program is free software; you can redistribute it and/or
 * modify it under the terms of the GNU General Public License
 * as published by the Free Software Foundation; either version 2
 * of the License, or (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program; if not, write to the Free Software
 * Foundation, Inc., 51 Franklin Street, Fifth Floor, Boston, MA  02110-1301,
 * USA.
 */

/* Traffic through the tunnel, from the kernel's counters for its interface
 * in /sys/class/net. */

#include "wmvpn-net.h"

static char *interface;
static char *rx_path, *tx_path;
static guint64 last_rx, last_tx;

static gboolean read_counter(const char *path, guint64 *value)
{
	char *contents, *end;
	gboolean ok;

	if (!g_file_get_contents(path, &contents, NULL, NULL))
		return FALSE;

	*value = g_ascii_strtoull(contents, &end, 10);
	ok = end != contents;
	g_free(contents);

	return ok;
}

/* The counters start again from 0 whenever the tunnel is brought up, so a
   counter that has gone backwards counts as no traffic. */
static guint64 delta(guint64 now, guint64 *last)
{
	guint64 d = now >= *last ? now - *last : 0;

	*last = now;

	return d;
}

void wmvpn_net_init(const char *name)
{
	interface = g_strdup(name);
	rx_path = g_build_filename("/sys/class/net", name, "statistics",
				   "rx_bytes", NULL);
	tx_path = g_build_filename("/sys/class/net", name, "statistics",
				   "tx_bytes", NULL);

	/* Start from whatever has already gone through. */
	if (!read_counter(rx_path, &last_rx) ||
	    !read_counter(tx_path, &last_tx))
		last_rx = last_tx = 0;
}

const char *wmvpn_net_interface(void)
{
	return interface;
}

void wmvpn_net_sample(guint64 *rx, guint64 *tx)
{
	guint64 now_rx, now_tx;

	if (!read_counter(rx_path, &now_rx) ||
	    !read_counter(tx_path, &now_tx)) {
		*rx = *tx = 0;
		last_rx = last_tx = 0;
		return;
	}

	*rx = delta(now_rx, &last_rx);
	*tx = delta(now_tx, &last_tx);
}
