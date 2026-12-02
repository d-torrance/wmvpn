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

#ifndef WMVPN_H
#define WMVPN_H

#define DOCKAPP_WIDTH 64
#define DOCKAPP_HEIGHT 64

/* The square the display and buttons fill.  Everything else, including
   the gaps between them, is shaped away so the dock tile shows. */
#define FACE_X 4
#define FACE_Y 4
#define FACE_SIZE 56

/* Along the top, as in wmifs and wmppp: a short sunken panel for the
   connection's name or the status word, and a smaller one beside it for an
   LED that shows the state. */
#define LED_WIDTH 11
#define TOP_X FACE_X
#define TOP_Y FACE_Y
#define TOP_WIDTH (FACE_SIZE - 1 - LED_WIDTH)
#define TOP_HEIGHT 13
#define LED_X (TOP_X + TOP_WIDTH + 1)
#define LED_Y TOP_Y
#define LED_HEIGHT TOP_HEIGHT

/* The sunken display below it: the traffic graph, and the interface and
   connection time under that. */
#define DISPLAY_X FACE_X
#define DISPLAY_Y (TOP_Y + TOP_HEIGHT + 1)
#define DISPLAY_WIDTH FACE_SIZE
#define DISPLAY_HEIGHT 28

#define GRAPH_X 6
#define GRAPH_Y (DISPLAY_Y + 2)
#define GRAPH_WIDTH 52
#define GRAPH_HEIGHT 15

/* Below the display: the current throughput on the left, and the connect
   and stop buttons, small squares as in wmppp, on the right. */
#define BUTTON_Y 48
#define BUTTON_WIDTH 12
#define BUTTON_HEIGHT 12
#define STOP_X (FACE_X + FACE_SIZE - BUTTON_WIDTH)
#define CONNECT_X (STOP_X - 1 - BUTTON_WIDTH)

#define RATE_X FACE_X
#define RATE_Y BUTTON_Y
#define RATE_WIDTH (CONNECT_X - 1 - RATE_X)
#define RATE_HEIGHT BUTTON_HEIGHT

#endif /* WMVPN_H */
