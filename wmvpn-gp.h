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

#ifndef WMVPN_GP_H
#define WMVPN_GP_H

#include <glib.h>

/* What the dock shows.  The AUTH to PASSCODE states are all part of one
   connection attempt and differ only in what we are waiting for. */
typedef enum {
	GP_UNKNOWN,			/* no answer from globalprotect yet */
	GP_DISCONNECTED,
	GP_CONNECTING,
	GP_AUTH,			/* a dialog is open */
	GP_PUSH,			/* waiting for the push to be approved */
	GP_PHONE,			/* waiting for the call to be answered */
	GP_PASSCODE,			/* passcode sent, waiting for a verdict */
	GP_CONNECTED,
	GP_DISCONNECTING,
	GP_ERROR			/* the last attempt failed */
} GpState;

typedef enum {
	FACTOR_PUSH,
	FACTOR_PHONE,
	FACTOR_ASK
} FactorMode;

typedef struct {
	const char *gp;			/* the globalprotect binary */
	const char *portal;		/* NULL: let globalprotect choose */
	const char *username;		/* NULL: ask, or let it choose */
	FactorMode factor;
	guint interval;			/* seconds between status polls */
} GpConfig;

typedef void (*GpChangedFunc)(void);

/* Start polling.  changed is called whenever wmvpn_gp_state() changes. */
void wmvpn_gp_init(const GpConfig *config, GpChangedFunc changed);

/* Stop any connection attempt in progress, leaving an established tunnel
   alone. */
void wmvpn_gp_shutdown(void);

GpState wmvpn_gp_state(void);

/* When the tunnel came up, on the g_get_monotonic_time() clock, or 0 when it
   is not up. */
gint64 wmvpn_gp_connected_since(void);

/* Whether there is anything for wmvpn_gp_connect() or wmvpn_gp_stop() to do
   right now. */
gboolean wmvpn_gp_can_connect(void);
gboolean wmvpn_gp_can_stop(void);

void wmvpn_gp_connect(void);

/* Disconnect, or abandon an attempt in progress. */
void wmvpn_gp_stop(void);

#endif /* WMVPN_GP_H */
