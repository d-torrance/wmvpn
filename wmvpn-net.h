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

#ifndef WMVPN_NET_H
#define WMVPN_NET_H

#include <glib.h>

/* Watch the tunnel interface, e.g. "gpd0". */
void wmvpn_net_init(const char *interface);

const char *wmvpn_net_interface(void);

/* Bytes received and sent since the last call.  Both are 0 while the
   interface does not exist. */
void wmvpn_net_sample(guint64 *rx, guint64 *tx);

#endif /* WMVPN_NET_H */
