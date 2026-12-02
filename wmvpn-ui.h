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

#ifndef WMVPN_UI_H
#define WMVPN_UI_H

#include "wmvpn-backend.h"

typedef enum {
	UI_BUTTON_NONE,
	UI_BUTTON_CONNECT,
	UI_BUTTON_STOP
} UiButton;

/* Show the state of vpn, and the traffic through interface, or through the
   backend's own interface if that is NULL. */
void wmvpn_ui_init(const VpnBackend *vpn, const char *interface);

/* Redraw from the current state.  Cheap; call whenever anything changes. */
void wmvpn_ui_render(void);

/* The button at x, y, if any. */
UiButton wmvpn_ui_button_at(int x, int y);

/* Draw a button sunken while the pointer holds it down. */
void wmvpn_ui_set_pressed(UiButton button);

/* Whether clicking a button would do anything right now. */
gboolean wmvpn_ui_button_enabled(UiButton button);

#endif /* WMVPN_UI_H */
