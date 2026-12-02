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

#ifndef WMVPN_NM_H
#define WMVPN_NM_H

#include "wmvpn-backend.h"

/* Drive the NetworkManager connection whose name or UUID is connection, or
   if that is NULL, the first VPN or WireGuard connection.  Returns NULL and
   sets error if NetworkManager is not running or has no such connection.
   changed is called whenever the state changes. */
const VpnBackend *wmvpn_nm_backend(const char *connection,
				   VpnChangedFunc changed, GError **error);

#endif /* WMVPN_NM_H */
