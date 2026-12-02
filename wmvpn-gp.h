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

#include "wmvpn-backend.h"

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

/* The interface GlobalProtect's client gives its tunnel on Linux. */
#define GP_INTERFACE "gpd0"

/* Start polling.  changed is called whenever the state changes. */
const VpnBackend *wmvpn_gp_backend(const GpConfig *config,
				   VpnChangedFunc changed);

#endif /* WMVPN_GP_H */
