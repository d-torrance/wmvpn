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

/* Everything outside this square is shaped away so the dock tile shows. */
#define FACE_X 4
#define FACE_Y 4
#define FACE_SIZE 56

/* The sunken display: a title, the padlock and the status word. */
#define LCD_X FACE_X
#define LCD_Y FACE_Y
#define LCD_WIDTH FACE_SIZE
#define LCD_HEIGHT 38

/* The one button, below the display. */
#define BUTTON_X FACE_X
#define BUTTON_Y 45
#define BUTTON_WIDTH FACE_SIZE
#define BUTTON_HEIGHT 15

#endif /* WMVPN_H */
