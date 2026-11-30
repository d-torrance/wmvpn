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

#ifndef WMVPN_ASKPASS_CLIENT_H
#define WMVPN_ASKPASS_CLIENT_H

#include <glib.h>

typedef struct WmvpnAskpass WmvpnAskpass;

/* lines holds the helper's answers, one per line, or is NULL if the user
   cancelled or the helper could not be run.  It is wiped and freed as soon as
   the callback returns, so copy anything that has to outlive it. */
typedef void (*WmvpnAskpassFunc)(char **lines, gpointer user_data);

/* Run wmvpn-askpass with the given arguments (not including the program
   name).  Returns NULL if no helper could be spawned, in which case the
   callback is never invoked. */
WmvpnAskpass *wmvpn_askpass_run(const char *const *args,
				WmvpnAskpassFunc callback, gpointer user_data);

/* Abandon a running prompt.  The callback will not be invoked afterwards. */
void wmvpn_askpass_cancel(WmvpnAskpass *askpass);

#endif /* WMVPN_ASKPASS_CLIENT_H */
