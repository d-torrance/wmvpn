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
#include <limits.h>
#include <string.h>

#include "wmvpn.h"
#include "wmvpn-backend.h"
#include "wmvpn-net.h"
#include "wmvpn-ui.h"

/* The display follows wmnm: sea green on near black.  The top row, the
   connection's name or the status word, takes its colour from the state
   instead. */
#define COLOR_LCD_BG "#181818"
#define COLOR_GRID "#203c3a"
#define COLOR_LABEL_DIM "#7f7f7f"
#define COLOR_ON "#00e500"
#define COLOR_OFF "#7f7f7f"
#define COLOR_BUSY "#ffb000"
#define COLOR_BUSY_DIM "#4c3500"
#define COLOR_ERROR "#ff3030"
#define COLOR_RX "light sea green"
#define COLOR_TX "#5fa0ff"
#define COLOR_LED_OFF "#303030"

/* Window Maker's own bevel colours, as in its title bars and WINGs. */
#define COLOR_FACE "#aeaaae"
#define COLOR_LIGHT "#f7f7ff"
#define COLOR_SHADOW "#515561"
#define COLOR_LABEL "#000000"
#define COLOR_LABEL_DISABLED "#7f7f7f"

#define BLINK_MS 500

/* A name too long for the top row scrolls by a pixel this often, with this much
   space before it comes round again. */
#define SCROLL_MS 100
#define SCROLL_GAP 18

/* The top row, left of the activity lights. */
#define NAME_X (TOP_X + 3)
#define NAME_Y (TOP_Y + 1)
#define NAME_WIDTH 43
#define NAME_HEIGHT (TOP_HEIGHT - 2)

/* Never scale the graph below this many bytes a second, so that a trickle
   of keepalives does not fill it. */
#define GRAPH_MIN_PEAK 1024

/* The icons are stencils: what is not None is painted in whatever colour
   the state calls for. */
static char *tx_xpm[] = {
	"5 3 2 1",
	". c None",
	"# c #000000",
	"..#..",
	".###.",
	"#####",
};

static char *rx_xpm[] = {
	"5 3 2 1",
	". c None",
	"# c #000000",
	"#####",
	".###.",
	"..#..",
};

static char *connect_xpm[] = {
	"4 7 2 1",
	". c None",
	"# c #000000",
	"#...",
	"##..",
	"###.",
	"####",
	"###.",
	"##..",
	"#...",
};

static char *stop_xpm[] = {
	"6 6 2 1",
	". c None",
	"# c #000000",
	"######",
	"######",
	"######",
	"######",
	"######",
	"######",
};

typedef struct {
	Pixmap mask;
	unsigned short width, height;
} Icon;

static const VpnBackend *backend;
static const char *fixed_interface;	/* --interface, or NULL */
static Pixmap frame;
static GC gc;
static XFontStruct *small_font, *name_font;
static Icon tx_icon, rx_icon, connect_icon, stop_icon;
static UiButton pressed;
static gboolean blink_on;
static guint blink_timer;
static char *scroll_text;
static int scroll_offset;
static guint scroll_timer;

/* Bytes a second through the tunnel, oldest first. */
static guint64 rx_history[GRAPH_WIDTH], tx_history[GRAPH_WIDTH];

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

static void load_icon(Icon *icon, char **data)
{
	Pixmap pixmap;

	if (!DAMakePixmapFromData(data, &pixmap, &icon->mask, &icon->width,
				  &icon->height) || !icon->mask)
		DAError("cannot create icon");
	XFreePixmap(DADisplay, pixmap);
}

static void fill(const char *name, int x, int y, int width, int height)
{
	XSetForeground(DADisplay, gc, color(name));
	XFillRectangle(DADisplay, frame, gc, x, y, width, height);
}

static void draw_icon(const Icon *icon, const char *name, int x, int y)
{
	XSetClipMask(DADisplay, gc, icon->mask);
	XSetClipOrigin(DADisplay, gc, x, y);
	fill(name, x, y, icon->width, icon->height);
	XSetClipMask(DADisplay, gc, None);
}

/* A one pixel bevel: light above and left and shadow below and right when
   raised, the other way round when sunken. */
static void bevel(int x, int y, int width, int height, gboolean raised)
{
	const char *top = raised ? COLOR_LIGHT : COLOR_SHADOW;
	const char *bottom = raised ? COLOR_SHADOW : COLOR_LIGHT;
	int r = x + width - 1, b = y + height - 1;

	XSetForeground(DADisplay, gc, color(top));
	XDrawLine(DADisplay, frame, gc, x, y, r - 1, y);
	XDrawLine(DADisplay, frame, gc, x, y, x, b - 1);
	XSetForeground(DADisplay, gc, color(bottom));
	XDrawLine(DADisplay, frame, gc, x, b, r, b);
	XDrawLine(DADisplay, frame, gc, r, y, r, b);
}

/* As much of str as fits in width. */
static void text_clipped(XFontStruct *font, const char *name, const char *str,
			 int x, int baseline, int width)
{
	int length = strlen(str);

	while (length > 0 && XTextWidth(font, str, length) > width)
		length--;

	XSetFont(DADisplay, gc, font->fid);
	XSetForeground(DADisplay, gc, color(name));
	XDrawString(DADisplay, frame, gc, x, baseline, str, length);
}

static void text(XFontStruct *font, const char *name, const char *str,
		 int x, int baseline)
{
	text_clipped(font, name, str, x, baseline, INT_MAX);
}

static int text_width(XFontStruct *font, const char *str)
{
	return XTextWidth(font, str, strlen(str));
}

static gboolean busy(VpnState state)
{
	switch (state) {
	case VPN_CONNECTING:
	case VPN_AUTH:
	case VPN_PUSH:
	case VPN_PHONE:
	case VPN_PASSCODE:
	case VPN_DISCONNECTING:
		return TRUE;
	default:
		return FALSE;
	}
}

static const char *status_word(VpnState state)
{
	switch (state) {
	case VPN_DISCONNECTED:
		return "OFF";
	case VPN_CONNECTING:
		return "CONN";
	case VPN_AUTH:
		return "AUTH";
	case VPN_PUSH:
		return "PUSH";
	case VPN_PHONE:
		return "PHONE";
	case VPN_PASSCODE:
		return "CODE";
	case VPN_CONNECTED:
		return "ON";
	case VPN_DISCONNECTING:
		return "DISC";
	case VPN_ERROR:
		return "ERR";
	case VPN_UNKNOWN:
	default:
		return "----";
	}
}

static const char *status_color(VpnState state)
{
	if (busy(state))
		return COLOR_BUSY;

	switch (state) {
	case VPN_CONNECTED:
		return COLOR_ON;
	case VPN_ERROR:
		return COLOR_ERROR;
	default:
		return COLOR_OFF;
	}
}

gboolean wmvpn_ui_button_enabled(UiButton button)
{
	switch (button) {
	case UI_BUTTON_CONNECT:
		return backend->can_connect();
	case UI_BUTTON_STOP:
		return backend->can_stop();
	default:
		return FALSE;
	}
}

static gboolean in_button(int button_x, int x, int y)
{
	return x >= button_x && x < button_x + BUTTON_WIDTH &&
		y >= BUTTON_Y && y < BUTTON_Y + BUTTON_HEIGHT;
}

UiButton wmvpn_ui_button_at(int x, int y)
{
	if (in_button(CONNECT_X, x, y))
		return UI_BUTTON_CONNECT;
	if (in_button(STOP_X, x, y))
		return UI_BUTTON_STOP;

	return UI_BUTTON_NONE;
}

static gboolean blink(gpointer user_data)
{
	(void)user_data;

	blink_on = !blink_on;
	wmvpn_ui_render();

	return G_SOURCE_CONTINUE;
}

/* Blink the status word only while something is happening. */
static void update_blink(VpnState state)
{
	if (busy(state) && !blink_timer) {
		blink_on = TRUE;
		blink_timer = g_timeout_add(BLINK_MS, blink, NULL);
	} else if (!busy(state) && blink_timer) {
		g_source_remove(blink_timer);
		blink_timer = 0;
	}
}

static const char *interface(void)
{
	return fixed_interface ? fixed_interface : backend->interface();
}

static gboolean scroll(gpointer user_data)
{
	(void)user_data;

	scroll_offset++;
	wmvpn_ui_render();

	return G_SOURCE_CONTINUE;
}

/* The top row, scrolling if it is too long for it. */
static void draw_top_row(const char *name, const char *color)
{
	XRectangle row = {NAME_X, NAME_Y, NAME_WIDTH, NAME_HEIGHT};
	int baseline = TOP_Y + 2 + name_font->ascent;
	int width = text_width(name_font, name);

	if (g_strcmp0(name, scroll_text) != 0) {
		g_free(scroll_text);
		scroll_text = g_strdup(name);
		scroll_offset = 0;
	}

	if (width <= NAME_WIDTH) {
		if (scroll_timer) {
			g_source_remove(scroll_timer);
			scroll_timer = 0;
		}
		text(name_font, color, name, NAME_X, baseline);
		return;
	}

	if (!scroll_timer)
		scroll_timer = g_timeout_add(SCROLL_MS, scroll, NULL);
	scroll_offset %= width + SCROLL_GAP;

	XSetClipRectangles(DADisplay, gc, 0, 0, &row, 1, Unsorted);
	text(name_font, color, name, NAME_X - scroll_offset, baseline);
	text(name_font, color, name,
	     NAME_X - scroll_offset + width + SCROLL_GAP, baseline);
	XSetClipMask(DADisplay, gc, None);
}

/* Take a sample of the traffic every second and scroll it into the
   graph. */
static gboolean sample(gpointer user_data)
{
	(void)user_data;

	memmove(rx_history, rx_history + 1,
		(GRAPH_WIDTH - 1) * sizeof(*rx_history));
	memmove(tx_history, tx_history + 1,
		(GRAPH_WIDTH - 1) * sizeof(*tx_history));
	wmvpn_net_sample(interface(), &rx_history[GRAPH_WIDTH - 1],
			 &tx_history[GRAPH_WIDTH - 1]);
	wmvpn_ui_render();

	return G_SOURCE_CONTINUE;
}

static int bar_height(guint64 value, guint64 peak)
{
	if (!value)
		return 0;

	return MAX(1, value * GRAPH_HEIGHT / peak);
}

static void bar(const char *name, int x, int height)
{
	if (height)
		fill(name, x, GRAPH_Y + GRAPH_HEIGHT - height, 1, height);
}

/* Received and sent, each scaled to the busiest second shown, the shorter
   drawn over the taller so both can be seen. */
static void draw_graph(void)
{
	guint64 peak = GRAPH_MIN_PEAK;
	int i, rx, tx, x;

	XSetForeground(DADisplay, gc, color(COLOR_GRID));
	for (x = GRAPH_X; x < GRAPH_X + GRAPH_WIDTH; x += 2) {
		XDrawPoint(DADisplay, frame, gc, x, GRAPH_Y);
		XDrawPoint(DADisplay, frame, gc, x,
			   GRAPH_Y + GRAPH_HEIGHT / 2);
	}

	for (i = 0; i < GRAPH_WIDTH; i++)
		peak = MAX(peak, MAX(rx_history[i], tx_history[i]));

	for (i = 0; i < GRAPH_WIDTH; i++) {
		rx = bar_height(rx_history[i], peak);
		tx = bar_height(tx_history[i], peak);
		x = GRAPH_X + i;
		if (rx >= tx) {
			bar(COLOR_RX, x, rx);
			bar(COLOR_TX, x, tx);
		} else {
			bar(COLOR_TX, x, tx);
			bar(COLOR_RX, x, rx);
		}
	}
}

/* How long the tunnel has been up, as HH:MM. */
static void format_uptime(char *buffer, size_t size)
{
	gint64 since = backend->connected_since(), minutes;

	if (!since) {
		g_strlcpy(buffer, "--:--", size);
		return;
	}

	minutes = (g_get_monotonic_time() - since) / (60 * G_USEC_PER_SEC);
	g_snprintf(buffer, size, "%02d:%02d",
		   (int)MIN(minutes / 60, 99), (int)(minutes % 60));
}

/* Bytes a second, in at most five characters: 512B, 3.4K, 340K, 1.2M. */
static void format_rate(char *buffer, size_t size, guint64 rate)
{
	static const char units[] = "BKMGT";
	double value = rate;
	int unit = 0;

	while (value >= 1024 && units[unit + 1]) {
		value /= 1024;
		unit++;
	}

	if (unit > 0 && value < 9.95)
		g_snprintf(buffer, size, "%.1f%c", value, units[unit]);
	else
		g_snprintf(buffer, size, "%d%c", (int)value, units[unit]);
}

/* Received and sent in the last second, in its own small display. */
static void draw_rate(void)
{
	int last = GRAPH_WIDTH - 1;
	char rate[8];

	if (interface())
		format_rate(rate, sizeof(rate),
			    rx_history[last] + tx_history[last]);
	else
		g_strlcpy(rate, "--", sizeof(rate));

	fill(COLOR_LCD_BG, RATE_X, RATE_Y, RATE_WIDTH, RATE_HEIGHT);
	bevel(RATE_X, RATE_Y, RATE_WIDTH, RATE_HEIGHT, FALSE);
	text(small_font, COLOR_RX, rate,
	     RATE_X + RATE_WIDTH - 3 - text_width(small_font, rate),
	     RATE_Y + RATE_HEIGHT - 3);
}

static void draw_button(UiButton button, int x, const Icon *icon)
{
	gboolean enabled = wmvpn_ui_button_enabled(button);
	int sunken = pressed == button && enabled;

	fill(COLOR_FACE, x, BUTTON_Y, BUTTON_WIDTH, BUTTON_HEIGHT);
	bevel(x, BUTTON_Y, BUTTON_WIDTH, BUTTON_HEIGHT, !sunken);
	draw_icon(icon, enabled ? COLOR_LABEL : COLOR_LABEL_DISABLED,
		  x + (BUTTON_WIDTH - icon->width) / 2 + sunken,
		  BUTTON_Y + (BUTTON_HEIGHT - icon->height) / 2 + sunken);
}

void wmvpn_ui_render(void)
{
	VpnState state = backend->state();
	const char *name = backend->name();
	const char *top_color = status_color(state);
	int last = GRAPH_WIDTH - 1, uptime_x;
	char uptime[8];

	update_blink(state);
	if (busy(state) && !blink_on)
		top_color = COLOR_BUSY_DIM;

	/* the top row: which VPN while it is up, and otherwise what it is
	   doing */
	fill(COLOR_LCD_BG, TOP_X, TOP_Y, TOP_WIDTH, TOP_HEIGHT);
	bevel(TOP_X, TOP_Y, TOP_WIDTH, TOP_HEIGHT, FALSE);
	draw_top_row(state == VPN_CONNECTED && name ? name : status_word(state),
		     top_color);
	draw_icon(&tx_icon, tx_history[last] ? COLOR_TX : COLOR_LED_OFF,
		  TOP_X + 48, TOP_Y + 2);
	draw_icon(&rx_icon, rx_history[last] ? COLOR_RX : COLOR_LED_OFF,
		  TOP_X + 48, TOP_Y + 8);

	/* the display */
	fill(COLOR_LCD_BG, DISPLAY_X, DISPLAY_Y, DISPLAY_WIDTH, DISPLAY_HEIGHT);
	bevel(DISPLAY_X, DISPLAY_Y, DISPLAY_WIDTH, DISPLAY_HEIGHT, FALSE);

	draw_graph();

	/* the interface, cut short if need be to leave room for the time */
	format_uptime(uptime, sizeof(uptime));
	uptime_x = DISPLAY_X + DISPLAY_WIDTH - 3 -
		text_width(small_font, uptime);
	if (interface())
		text_clipped(small_font, COLOR_LABEL_DIM, interface(),
			     DISPLAY_X + 3, DISPLAY_Y + DISPLAY_HEIGHT - 3,
			     uptime_x - 2 - (DISPLAY_X + 3));
	text(small_font, state == VPN_CONNECTED ? COLOR_ON : COLOR_OFF, uptime,
	     uptime_x, DISPLAY_Y + DISPLAY_HEIGHT - 3);

	/* below it */
	draw_rate();
	draw_button(UI_BUTTON_CONNECT, CONNECT_X, &connect_icon);
	draw_button(UI_BUTTON_STOP, STOP_X, &stop_icon);

	DASetPixmap(frame);
}

void wmvpn_ui_set_pressed(UiButton button)
{
	if (button == pressed)
		return;

	pressed = button;
	wmvpn_ui_render();
}

void wmvpn_ui_init(const VpnBackend *vpn, const char *vpn_interface)
{
	Pixmap mask;
	GC mask_gc;

	backend = vpn;
	fixed_interface = vpn_interface;

	frame = DAMakePixmap();
	gc = XCreateGC(DADisplay, frame, 0, NULL);
	small_font = load_font("5x8");
	name_font = load_font("6x10");

	load_icon(&tx_icon, tx_xpm);
	load_icon(&rx_icon, rx_xpm);
	load_icon(&connect_icon, connect_xpm);
	load_icon(&stop_icon, stop_xpm);

	/* Keep only the displays and the buttons, so the dock tile shows around
	   and between them. */
	mask = DAMakeShape();
	mask_gc = XCreateGC(DADisplay, mask, 0, NULL);
	XSetForeground(DADisplay, mask_gc, 0);
	XFillRectangle(DADisplay, mask, mask_gc, 0, 0, DOCKAPP_WIDTH,
		       DOCKAPP_HEIGHT);
	XSetForeground(DADisplay, mask_gc, 1);
	XFillRectangle(DADisplay, mask, mask_gc, TOP_X, TOP_Y, TOP_WIDTH,
		       TOP_HEIGHT);
	XFillRectangle(DADisplay, mask, mask_gc, DISPLAY_X, DISPLAY_Y,
		       DISPLAY_WIDTH, DISPLAY_HEIGHT);
	XFillRectangle(DADisplay, mask, mask_gc, RATE_X, RATE_Y, RATE_WIDTH,
		       RATE_HEIGHT);
	XFillRectangle(DADisplay, mask, mask_gc, CONNECT_X, BUTTON_Y,
		       BUTTON_WIDTH, BUTTON_HEIGHT);
	XFillRectangle(DADisplay, mask, mask_gc, STOP_X, BUTTON_Y,
		       BUTTON_WIDTH, BUTTON_HEIGHT);
	XFreeGC(DADisplay, mask_gc);
	DASetShape(mask);
	XFreePixmap(DADisplay, mask);

	g_timeout_add_seconds(1, sample, NULL);
}
