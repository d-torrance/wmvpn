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

#include <libdockapp/dockapp.h>
#include <string.h>

#include "wmvpn.h"
#include "wmvpn-gp.h"
#include "wmvpn-ui.h"

/* The display follows wmnm: sea green on near black.  The padlock and the
   status word take their colour from the state instead. */
#define COLOR_LCD_BG "#181818"
#define COLOR_TITLE "light sea green"
#define COLOR_ON "#00e500"
#define COLOR_OFF "#7f7f7f"
#define COLOR_BUSY "#ffb000"
#define COLOR_BUSY_DIM "#4c3500"
#define COLOR_ERROR "#ff3030"

/* Window Maker's own bevel colours, as in its title bars and WINGs. */
#define COLOR_FACE "#aeaaae"
#define COLOR_LIGHT "#f7f7ff"
#define COLOR_SHADOW "#515561"
#define COLOR_DARK "#000000"
#define COLOR_LABEL "#000000"
#define COLOR_LABEL_DISABLED "#7f7f7f"

#define BLINK_MS 500

static Pixmap frame;
static GC gc;
static XFontStruct *small_font, *status_font;
static gboolean pressed, blink_on;
static guint blink_timer;

static unsigned long color(const char *name)
{
	return DAGetColor((char *)name);
}

static XFontStruct *load_font(const char *name)
{
	XFontStruct *font = XLoadQueryFont(DADisplay, name);

	if (!font)
		font = XLoadQueryFont(DADisplay, "fixed");
	if (!font)
		DAError("cannot load font %s or fixed", name);

	return font;
}

static void fill(const char *name, int x, int y, int width, int height)
{
	XSetForeground(DADisplay, gc, color(name));
	XFillRectangle(DADisplay, frame, gc, x, y, width, height);
}

/* A two pixel bevel.  Raised: light above and left, shadow and black below
   and right.  Sunken is the same with the corners swapped. */
static void bevel(int x, int y, int width, int height, gboolean raised)
{
	const char *top = raised ? COLOR_LIGHT : COLOR_SHADOW;
	const char *top_inner = raised ? COLOR_FACE : COLOR_DARK;
	const char *bottom = raised ? COLOR_DARK : COLOR_LIGHT;
	const char *bottom_inner = raised ? COLOR_SHADOW : COLOR_FACE;
	int r = x + width - 1, b = y + height - 1;

	XSetForeground(DADisplay, gc, color(top));
	XDrawLine(DADisplay, frame, gc, x, y, r - 1, y);
	XDrawLine(DADisplay, frame, gc, x, y, x, b - 1);
	XSetForeground(DADisplay, gc, color(top_inner));
	XDrawLine(DADisplay, frame, gc, x + 1, y + 1, r - 2, y + 1);
	XDrawLine(DADisplay, frame, gc, x + 1, y + 1, x + 1, b - 2);
	XSetForeground(DADisplay, gc, color(bottom));
	XDrawLine(DADisplay, frame, gc, x, b, r, b);
	XDrawLine(DADisplay, frame, gc, r, y, r, b);
	XSetForeground(DADisplay, gc, color(bottom_inner));
	XDrawLine(DADisplay, frame, gc, x + 1, b - 1, r - 1, b - 1);
	XDrawLine(DADisplay, frame, gc, r - 1, y + 1, r - 1, b - 1);
}

static void text(XFontStruct *font, const char *name, const char *str,
		 int x, int baseline)
{
	XSetFont(DADisplay, gc, font->fid);
	XSetForeground(DADisplay, gc, color(name));
	XDrawString(DADisplay, frame, gc, x, baseline, str, strlen(str));
}

static int text_width(XFontStruct *font, const char *str)
{
	return XTextWidth(font, str, strlen(str));
}

/* A 14x22 padlock with its top left corner at x, y.  Open, the shackle is
   raised and its left leg has come out of the body. */
static void draw_lock(int x, int y, gboolean locked, const char *name)
{
	int top = locked ? y + 4 : y;

	XSetForeground(DADisplay, gc, color(name));
	XSetLineAttributes(DADisplay, gc, 2, LineSolid, CapButt, JoinMiter);

	/* the shackle: a half circle and two legs */
	XDrawArc(DADisplay, frame, gc, x + 3, top + 1, 8, 9, 0, 180 * 64);
	XDrawLine(DADisplay, frame, gc, x + 10, top + 5, x + 10, y + 12);
	XDrawLine(DADisplay, frame, gc, x + 3, top + 5, x + 3,
		  locked ? y + 12 : top + 7);

	XSetLineAttributes(DADisplay, gc, 0, LineSolid, CapButt, JoinMiter);

	/* the body, with a keyhole */
	XFillRectangle(DADisplay, frame, gc, x, y + 12, 14, 10);
	fill(COLOR_LCD_BG, x + 6, y + 15, 2, 4);
}

static gboolean busy(GpState state)
{
	switch (state) {
	case GP_CONNECTING:
	case GP_AUTH:
	case GP_PUSH:
	case GP_PHONE:
	case GP_PASSCODE:
	case GP_DISCONNECTING:
		return TRUE;
	default:
		return FALSE;
	}
}

static const char *status_word(GpState state)
{
	switch (state) {
	case GP_DISCONNECTED:
		return "OFF";
	case GP_CONNECTING:
		return "CONN";
	case GP_AUTH:
		return "AUTH";
	case GP_PUSH:
		return "PUSH";
	case GP_PHONE:
		return "PHONE";
	case GP_PASSCODE:
		return "CODE";
	case GP_CONNECTED:
		return "ON";
	case GP_DISCONNECTING:
		return "DISC";
	case GP_ERROR:
		return "ERR";
	case GP_UNKNOWN:
	default:
		return "----";
	}
}

static const char *status_color(GpState state)
{
	if (busy(state))
		return COLOR_BUSY;

	switch (state) {
	case GP_CONNECTED:
		return COLOR_ON;
	case GP_ERROR:
		return COLOR_ERROR;
	default:
		return COLOR_OFF;
	}
}

static const char *button_label(GpState state)
{
	switch (state) {
	case GP_CONNECTED:
	case GP_DISCONNECTING:
		return "Disconnect";
	case GP_CONNECTING:
	case GP_AUTH:
	case GP_PUSH:
	case GP_PHONE:
	case GP_PASSCODE:
		return "Cancel";
	default:
		return "Connect";
	}
}

gboolean wmvpn_ui_button_enabled(void)
{
	return wmvpn_gp_state() != GP_DISCONNECTING;
}

static gboolean blink(gpointer user_data)
{
	(void)user_data;

	blink_on = !blink_on;
	wmvpn_ui_render();

	return G_SOURCE_CONTINUE;
}

/* Blink the padlock only while something is happening. */
static void update_blink(GpState state)
{
	if (busy(state) && !blink_timer) {
		blink_on = TRUE;
		blink_timer = g_timeout_add(BLINK_MS, blink, NULL);
	} else if (!busy(state) && blink_timer) {
		g_source_remove(blink_timer);
		blink_timer = 0;
	}
}

void wmvpn_ui_render(void)
{
	GpState state = wmvpn_gp_state();
	const char *word = status_word(state);
	const char *label = button_label(state);
	const char *lock_color = status_color(state);
	int sunken = pressed && wmvpn_ui_button_enabled();

	update_blink(state);
	if (busy(state) && !blink_on)
		lock_color = COLOR_BUSY_DIM;

	/* the display */
	fill(COLOR_LCD_BG, LCD_X, LCD_Y, LCD_WIDTH, LCD_HEIGHT);
	bevel(LCD_X, LCD_Y, LCD_WIDTH, LCD_HEIGHT, FALSE);
	text(small_font, COLOR_TITLE, "VPN", LCD_X + 4,
	     LCD_Y + 3 + small_font->ascent);
	draw_lock(LCD_X + 6, LCD_Y + 12, state == GP_CONNECTED, lock_color);
	text(status_font, status_color(state), word,
	     LCD_X + 23 + (LCD_WIDTH - 27 - text_width(status_font, word)) / 2,
	     LCD_Y + 26 + status_font->ascent / 2);

	/* the button */
	fill(COLOR_FACE, BUTTON_X, BUTTON_Y, BUTTON_WIDTH, BUTTON_HEIGHT);
	bevel(BUTTON_X, BUTTON_Y, BUTTON_WIDTH, BUTTON_HEIGHT, !sunken);
	text(small_font, wmvpn_ui_button_enabled() ? COLOR_LABEL
	     : COLOR_LABEL_DISABLED, label,
	     BUTTON_X + (BUTTON_WIDTH - text_width(small_font, label)) / 2
	     + sunken,
	     BUTTON_Y + (BUTTON_HEIGHT + small_font->ascent) / 2 + sunken);

	DASetPixmap(frame);
}

void wmvpn_ui_set_pressed(gboolean is_pressed)
{
	if (is_pressed == pressed)
		return;

	pressed = is_pressed;
	wmvpn_ui_render();
}

void wmvpn_ui_init(void)
{
	Pixmap mask;
	GC mask_gc;

	frame = DAMakePixmap();
	gc = XCreateGC(DADisplay, frame, 0, NULL);
	small_font = load_font("5x8");
	status_font = load_font("6x13bold");

	/* Clear the corners outside the face so the dock tile shows. */
	mask = DAMakeShape();
	mask_gc = XCreateGC(DADisplay, mask, 0, NULL);
	XSetForeground(DADisplay, mask_gc, 0);
	XFillRectangle(DADisplay, mask, mask_gc, 0, 0, DOCKAPP_WIDTH,
		       DOCKAPP_HEIGHT);
	XSetForeground(DADisplay, mask_gc, 1);
	XFillRectangle(DADisplay, mask, mask_gc, FACE_X, FACE_Y, FACE_SIZE,
		       FACE_SIZE);
	XFreeGC(DADisplay, mask_gc);
	DASetShape(mask);
	XFreePixmap(DADisplay, mask);

	fill(COLOR_FACE, 0, 0, DOCKAPP_WIDTH, DOCKAPP_HEIGHT);
}
