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

#ifndef WMVPN_LOOP_H
#define WMVPN_LOOP_H

#include <X11/Xlib.h>
#include <glib.h>

/* Attach the X connection to the default GMainContext so that X events and
   GLib sources (child processes, timers) are serviced by a single poll(),
   then run that loop.
   libdockapp's own DAEventLoop() is never entered. */
void wmvpn_loop_attach_x_source(Display *dpy);
void wmvpn_loop_run(void);
void wmvpn_loop_quit(void);

#endif /* WMVPN_LOOP_H */
