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

#ifndef WMVPN_BACKEND_H
#define WMVPN_BACKEND_H

#include <glib.h>

/* What the dock shows.  The AUTH to PASSCODE states are all part of one
   connection attempt and differ only in what we are waiting for; a backend
   uses those that it can tell apart. */
typedef enum {
	VPN_UNKNOWN,			/* no answer from the backend yet */
	VPN_DISCONNECTED,
	VPN_CONNECTING,
	VPN_AUTH,			/* a dialog is open */
	VPN_PUSH,			/* waiting for the push to be approved */
	VPN_PHONE,			/* waiting for the call to be answered */
	VPN_PASSCODE,			/* passcode sent, waiting for a verdict */
	VPN_CONNECTED,
	VPN_DISCONNECTING,
	VPN_ERROR			/* the last attempt failed */
} VpnState;

/* Called whenever anything a backend reports may have changed. */
typedef void (*VpnChangedFunc)(void);

/* One way of driving a VPN: GlobalProtect's own client, or NetworkManager. */
typedef struct {
	/* What is being driven, such as the connection's name. */
	const char *(*name)(void);

	VpnState (*state)(void);

	/* When the tunnel came up, on the g_get_monotonic_time() clock, or 0
	   when it is not up. */
	gint64 (*connected_since)(void);

	/* The tunnel's network interface, or NULL if it is not known. */
	const char *(*interface)(void);

	/* Whether there is anything for connect() or stop() to do right
	   now. */
	gboolean (*can_connect)(void);
	gboolean (*can_stop)(void);

	void (*connect)(void);

	/* Disconnect, or abandon an attempt in progress. */
	void (*stop)(void);

	/* Stop any connection attempt in progress, leaving an established
	   tunnel alone. */
	void (*shutdown)(void);
} VpnBackend;

#endif /* WMVPN_BACKEND_H */
