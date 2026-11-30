/* wmvpn-askpass - credential prompts for wmvpn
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

/* Three kinds of prompt, all printing their answers one per line on standard
 * output and exiting non-zero if the user cancels:
 *
 *   wmvpn-askpass --credentials   username, password and second factor
 *   wmvpn-askpass --factor-only   second factor alone
 *   wmvpn-askpass [PROMPT]        a single masked field, the askpass
 *                                 convention shared with ssh, git and sudo
 *
 * The second factor comes back as "push", "phone" or the passcode itself,
 * which is exactly what GlobalProtect's challenge prompt accepts.
 */

#include <WINGs/WINGs.h>
#include <X11/keysym.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define PANEL_WIDTH 320
#define MARGIN 20
#define LABEL_WIDTH 70
#define FIELD_X (MARGIN + LABEL_WIDTH + 5)
#define FIELD_WIDTH (PANEL_WIDTH - MARGIN - FIELD_X)
#define ROW_HEIGHT 30
#define BUTTON_HEIGHT 24

/* Two 16x16 eyes for the reveal button: an open one offering to show the
   password, a shut one offering to hide it again. */
#define EYE_WIDTH 16

static char *EYE_OPEN_XPM[] = {
	"16 16 2 1",
	"  c None",
	". c #202020",
	"                ",
	"                ",
	"                ",
	"                ",
	"     ......     ",
	"   ..      ..   ",
	"  .   ....   .  ",
	" .    ....    . ",
	" .    ....    . ",
	"  .   ....   .  ",
	"   ..      ..   ",
	"     ......     ",
	"                ",
	"                ",
	"                ",
	"                "
};

static char *EYE_SHUT_XPM[] = {
	"16 16 2 1",
	"  c None",
	". c #202020",
	"                ",
	"                ",
	"                ",
	"                ",
	"                ",
	"                ",
	"                ",
	" .            . ",
	"  ..        ..  ",
	"    ...  ...    ",
	"       ..       ",
	"   .   ..   .   ",
	"                ",
	"                ",
	"                ",
	"                "
};

typedef enum {
	MODE_SECRET,
	MODE_CREDENTIALS,
	MODE_FACTOR
} Mode;

typedef struct {
	WMScreen *screen;
	WMWindow *win;
	WMFont *font;
	WMTextField *username, *password, *passcode;
	WMButton *push, *phone, *code;
	WMButton *ok, *cancel;
	Bool done, accepted;
} Panel;

static void finish(Panel *panel, Bool accepted)
{
	panel->done = True;
	panel->accepted = accepted;
	WMBreakModalLoop(panel->screen);
}

static Bool field_empty(WMTextField *field)
{
	char *text = WMGetTextFieldText(field);
	Bool empty = !text || !*text;

	wfree(text);

	return empty;
}

/* Refuse to close on an answer GlobalProtect is certain to reject, and put
   the cursor where the missing piece goes. */
static WMTextField *first_missing(Panel *panel)
{
	if (panel->username && field_empty(panel->username))
		return panel->username;

	if (panel->code && WMGetButtonSelected(panel->code) &&
	    field_empty(panel->passcode))
		return panel->passcode;

	return NULL;
}

static void click_ok(WMWidget *self, void *data)
{
	Panel *panel = data;
	WMTextField *missing = first_missing(panel);

	(void)self;

	if (missing) {
		XBell(WMScreenDisplay(panel->screen), 0);
		WMSetFocusToWidget(missing);
		return;
	}

	finish(panel, True);
}

static void click_cancel(WMWidget *self, void *data)
{
	(void)self;

	finish((Panel *)data, False);
}

static void close_window(WMWidget *self, void *data)
{
	click_cancel(self, data);
}

static void key_press(XEvent *event, void *data)
{
	Panel *panel = data;
	KeySym ksym;

	XLookupString(&event->xkey, NULL, 0, &ksym, NULL);

	if (ksym == XK_Return || ksym == XK_KP_Enter)
		WMPerformButtonClick(panel->ok);
	else if (ksym == XK_Escape)
		WMPerformButtonClick(panel->cancel);
}

/* Return in any field means OK and Escape means Cancel, as in WINGs' own
   input panel.  Tab is left alone so it moves between the fields. */
static void ended_editing(void *data, WMNotification *notification)
{
	Panel *panel = data;

	switch ((uintptr_t)WMGetNotificationClientData(notification)) {
	case WMReturnTextMovement:
		WMPerformButtonClick(panel->ok);
		break;
	case WMEscapeTextMovement:
		WMPerformButtonClick(panel->cancel);
		break;
	default:
		break;
	}
}

/* Typing a passcode is as good as choosing Passcode: nobody should have to
   click the radio button first. */
static void passcode_changed(void *data, WMNotification *notification)
{
	Panel *panel = data;

	(void)notification;

	if (!WMGetButtonSelected(panel->code))
		WMPerformButtonClick(panel->code);
}

static void choose_code(WMWidget *self, void *data)
{
	Panel *panel = data;

	(void)self;

	WMSetFocusToWidget(panel->passcode);
}

static void toggle_secure(WMWidget *self, void *data)
{
	Panel *panel = data;
	Bool show = WMGetButtonSelected((WMButton *)self) ? True : False;

	WMSetTextFieldSecure(panel->password, !show);

	/* Clicking the button takes the focus away from where the user was
	   typing; hand it straight back. */
	WMSetFocusToWidget(panel->password);
}

static WMTextField *add_field(Panel *panel, const char *caption, int y,
			      Bool secure)
{
	WMTextField *field;
	WMLabel *label;

	if (caption) {
		label = WMCreateLabel(panel->win);
		WMMoveWidget(label, MARGIN, y + 2);
		WMResizeWidget(label, LABEL_WIDTH, 18);
		WMSetLabelText(label, caption);
		WMSetLabelTextAlignment(label, WARight);
		WMSetLabelFont(label, panel->font);
	}

	field = WMCreateTextField(panel->win);
	WMMoveWidget(field, caption ? FIELD_X : MARGIN, y);
	WMResizeWidget(field, caption ? FIELD_WIDTH : PANEL_WIDTH - 2 * MARGIN,
		       WMWidgetHeight(field));
	WMSetTextFieldFont(field, panel->font);
	WMSetTextFieldSecure(field, secure);
	WMAddNotificationObserver(ended_editing, panel,
				  WMTextDidEndEditingNotification, field);

	return field;
}

static WMButton *add_radio(Panel *panel, const char *caption, int x, int y,
			   int width)
{
	WMButton *radio = WMCreateRadioButton(panel->win);

	WMMoveWidget(radio, x, y);
	WMResizeWidget(radio, width, 20);
	WMSetButtonText(radio, caption);
	WMSetButtonFont(radio, panel->font);

	return radio;
}

/* Push, Phone and Passcode across one row with the passcode field beneath.
   Returns the y coordinate below the group. */
static int add_factor(Panel *panel, const char *factor, int y)
{
	WMLabel *label;

	label = WMCreateLabel(panel->win);
	WMMoveWidget(label, MARGIN, y + 1);
	WMResizeWidget(label, LABEL_WIDTH, 18);
	WMSetLabelText(label, "Factor");
	WMSetLabelTextAlignment(label, WARight);
	WMSetLabelFont(label, panel->font);

	panel->push = add_radio(panel, "Push", FIELD_X, y, 60);
	panel->phone = add_radio(panel, "Phone", FIELD_X + 62, y, 64);
	panel->code = add_radio(panel, "Passcode", FIELD_X + 128, y,
				FIELD_WIDTH - 128);
	WMGroupButtons(panel->push, panel->phone);
	WMGroupButtons(panel->push, panel->code);
	WMSetButtonAction(panel->code, choose_code, panel);

	panel->passcode = add_field(panel, NULL, y + 24, False);
	WMMoveWidget(panel->passcode, FIELD_X, y + 24);
	WMResizeWidget(panel->passcode, FIELD_WIDTH,
		       WMWidgetHeight(panel->passcode));
	WMAddNotificationObserver(passcode_changed, panel,
				  WMTextDidChangeNotification,
				  panel->passcode);

	if (factor && strcmp(factor, "phone") == 0)
		WMSetButtonSelected(panel->phone, True);
	else
		WMSetButtonSelected(panel->push, True);

	return y + 24 + ROW_HEIGHT;
}

/* The Show/Hide button shares the button row, at the left, as in
   wmnm-askpass. */
static void add_reveal(Panel *panel, int y)
{
	const char *label = "Show";
	const char *alt_label = "Hide";
	WMButton *reveal;
	WMPixmap *eye_open, *eye_shut;
	int tw, bw;

	reveal = WMCreateCustomButton(panel->win,
				      WBBPushInMask | WBBStateChangeMask);
	WMSetButtonText(reveal, label);
	WMSetButtonAltText(reveal, alt_label);
	WMSetButtonTextAlignment(reveal, WALeft);
	WMSetButtonImagePosition(reveal, WIPLeft);
	WMSetButtonFont(reveal, panel->font);
	WMSetButtonAction(reveal, toggle_secure, panel);

	eye_shut = WMCreatePixmapFromXPMData(panel->screen, EYE_SHUT_XPM);
	eye_open = WMCreatePixmapFromXPMData(panel->screen, EYE_OPEN_XPM);
	if (eye_shut && eye_open) {
		WMSetButtonImage(reveal, eye_open);
		WMSetButtonAltImage(reveal, eye_shut);
	}
	if (eye_shut)
		WMReleasePixmap(eye_shut);
	if (eye_open)
		WMReleasePixmap(eye_open);

	tw = WMWidthOfString(panel->font, label, strlen(label));
	bw = WMWidthOfString(panel->font, alt_label, strlen(alt_label));
	bw = EYE_WIDTH + (tw > bw ? tw : bw) + 24;
	WMMoveWidget(reveal, MARGIN, y);
	WMResizeWidget(reveal, bw, BUTTON_HEIGHT);
}

static void add_buttons(Panel *panel, int y)
{
	int w, aw;

	w = WMWidthOfString(panel->font, "OK", 2);
	aw = WMWidthOfString(panel->font, "Cancel", 6);
	if (aw > w)
		w = aw;
	w += 30;

	panel->ok = WMCreateCustomButton(panel->win, WBBPushInMask |
					 WBBPushChangeMask |
					 WBBPushLightMask);
	WMMoveWidget(panel->ok, PANEL_WIDTH - MARGIN - w, y);
	WMResizeWidget(panel->ok, w, BUTTON_HEIGHT);
	WMSetButtonText(panel->ok, "OK");
	WMSetButtonImage(panel->ok, WMGetSystemPixmap(panel->screen,
						      WSIReturnArrow));
	WMSetButtonAltImage(panel->ok,
			    WMGetSystemPixmap(panel->screen,
					      WSIHighlightedReturnArrow));
	WMSetButtonImagePosition(panel->ok, WIPRight);
	WMSetButtonFont(panel->ok, panel->font);
	WMSetButtonAction(panel->ok, click_ok, panel);

	panel->cancel = WMCreateCommandButton(panel->win);
	WMMoveWidget(panel->cancel, PANEL_WIDTH - MARGIN - 2 * w - 10, y);
	WMResizeWidget(panel->cancel, w, BUTTON_HEIGHT);
	WMSetButtonText(panel->cancel, "Cancel");
	WMSetButtonFont(panel->cancel, panel->font);
	WMSetButtonAction(panel->cancel, click_cancel, panel);
}

/* A large heading and a line of explanation, as in WINGs' own panels.
   Returns the y coordinate below them. */
static int add_heading(Panel *panel, const char *title, const char *message)
{
	WMFont *large;
	WMLabel *label;

	large = WMBoldSystemFontOfSize(panel->screen, 18);
	label = WMCreateLabel(panel->win);
	WMMoveWidget(label, MARGIN, 14);
	WMResizeWidget(label, PANEL_WIDTH - 2 * MARGIN,
		       WMFontHeight(large) + 4);
	WMSetLabelText(label, title);
	WMSetLabelTextAlignment(label, WALeft);
	WMSetLabelFont(label, large);
	WMReleaseFont(large);

	label = WMCreateLabel(panel->win);
	WMMoveWidget(label, MARGIN, 42);
	WMResizeWidget(label, PANEL_WIDTH - 2 * MARGIN,
		       WMFontHeight(panel->font) * 2 + 2);
	WMSetLabelText(label, message);
	WMSetLabelTextAlignment(label, WALeft);
	WMSetLabelWraps(label, True);
	WMSetLabelFont(label, panel->font);

	return 42 + WMFontHeight(panel->font) * 2 + 10;
}

static void print_field(WMTextField *field)
{
	char *text = WMGetTextFieldText(field);

	printf("%s\n", text ? text : "");

	/* Best effort: do not leave the secret sitting in freed memory. */
	if (text) {
		memset(text, 0, strlen(text));
		wfree(text);
	}
}

static void print_factor(Panel *panel)
{
	if (WMGetButtonSelected(panel->code))
		print_field(panel->passcode);
	else if (WMGetButtonSelected(panel->phone))
		printf("phone\n");
	else
		printf("push\n");
}

static void usage(void)
{
	fprintf(stderr,
		"usage: wmvpn-askpass [PROMPT]\n"
		"       wmvpn-askpass --credentials [--username USER] "
		"[--lock-username]\n"
		"                     [--no-username] [--factor push|phone] "
		"[--title TITLE]\n"
		"                     [--message TEXT]\n"
		"       wmvpn-askpass --factor-only [--factor push|phone] "
		"[--title TITLE]\n"
		"                     [--message TEXT]\n");
	exit(2);
}

int main(int argc, char **argv)
{
	Panel panel = { 0 };
	Mode mode = MODE_SECRET;
	const char *username = NULL, *factor = NULL, *title = NULL;
	const char *message = NULL;
	Bool lock_username = False, no_username = False;
	int i, y, px, py;

	WMInitializeApplication("wmvpn-askpass", &argc, argv);

	for (i = 1; i < argc; i++) {
		if (strcmp(argv[i], "--credentials") == 0)
			mode = MODE_CREDENTIALS;
		else if (strcmp(argv[i], "--lock-username") == 0)
			lock_username = True;
		else if (strcmp(argv[i], "--no-username") == 0)
			no_username = True;
		else if (strcmp(argv[i], "--factor-only") == 0)
			mode = MODE_FACTOR;
		else if (strcmp(argv[i], "--username") == 0 && i + 1 < argc)
			username = argv[++i];
		else if (strcmp(argv[i], "--factor") == 0 && i + 1 < argc)
			factor = argv[++i];
		else if (strcmp(argv[i], "--title") == 0 && i + 1 < argc)
			title = argv[++i];
		else if (strcmp(argv[i], "--message") == 0 && i + 1 < argc)
			message = argv[++i];
		else if (argv[i][0] == '-' && argv[i][1] == '-')
			usage();
		else
			message = argv[i];	/* the askpass prompt */
	}

	panel.screen = WMOpenScreen(NULL);
	if (!panel.screen) {
		fprintf(stderr, "wmvpn-askpass: cannot open display\n");
		return 1;
	}

	panel.font = WMSystemFontOfSize(panel.screen, 12);
	panel.win = WMCreateWindowWithStyle(panel.screen, "wmvpn-askpass",
					    WMTitledWindowMask |
					    WMClosableWindowMask);
	WMSetWindowTitle(panel.win, "wmvpn");
	WMSetWindowCloseAction(panel.win, close_window, &panel);

	switch (mode) {
	case MODE_CREDENTIALS:
		y = add_heading(&panel, title ? title : "GlobalProtect",
				message ? message : "Enter login credentials");
		/* GlobalProtect may already know who we are and ask only for
		   the password; then there is no username to show. */
		if (!no_username) {
			panel.username = add_field(&panel, "Username", y,
						   False);
			if (username)
				WMSetTextFieldText(panel.username, username);
			/* Once the client has been given the username, it
			   is too late to change it. */
			if (lock_username)
				WMSetTextFieldEditable(panel.username, False);
			y += ROW_HEIGHT;
		}
		panel.password = add_field(&panel, "Password", y, True);
		y = add_factor(&panel, factor, y + ROW_HEIGHT + 4);
		WMSetTextFieldNextTextField(panel.password, panel.passcode);
		WMSetTextFieldPrevTextField(panel.passcode, panel.password);
		if (panel.username && !lock_username) {
			WMSetTextFieldNextTextField(panel.username,
						    panel.password);
			WMSetTextFieldPrevTextField(panel.password,
						    panel.username);
			WMSetTextFieldNextTextField(panel.passcode,
						    panel.username);
			WMSetTextFieldPrevTextField(panel.username,
						    panel.passcode);
		} else {
			WMSetTextFieldNextTextField(panel.passcode,
						    panel.password);
			WMSetTextFieldPrevTextField(panel.password,
						    panel.passcode);
		}
		break;
	case MODE_FACTOR:
		y = add_heading(&panel, title ? title : "GlobalProtect",
				message ? message
				: "Choose a secondary factor");
		y = add_factor(&panel, factor, y);
		break;
	case MODE_SECRET:
	default:
		y = add_heading(&panel, title ? title : "GlobalProtect",
				message ? message : "Password:");
		panel.password = add_field(&panel, NULL, y, True);
		y += ROW_HEIGHT;
		break;
	}

	y += 6;
	if (panel.password)
		add_reveal(&panel, y);
	add_buttons(&panel, y);
	y += BUTTON_HEIGHT + 14;

	WMResizeWidget(panel.win, PANEL_WIDTH, y);
	WMCreateEventHandler(WMWidgetView(panel.win), KeyPressMask, key_press,
			     &panel);

	WMRealizeWidget(panel.win);
	WMMapSubwidgets(panel.win);

	px = (WMScreenWidth(panel.screen) - PANEL_WIDTH) / 2;
	py = (WMScreenHeight(panel.screen) - y) / 2;
	WMSetWindowInitialPosition(panel.win, px, py);
	WMMapWidget(panel.win);

	if (panel.username && !username && !lock_username)
		WMSetFocusToWidget(panel.username);
	else if (panel.password)
		WMSetFocusToWidget(panel.password);
	else
		WMSetFocusToWidget(panel.passcode);

	while (!panel.done)
		WMRunModalLoop(panel.screen, WMWidgetView(panel.win));

	if (!panel.accepted)
		return 1;		/* cancelled */

	switch (mode) {
	case MODE_CREDENTIALS:
		if (panel.username)
			print_field(panel.username);
		else
			printf("\n");
		print_field(panel.password);
		print_factor(&panel);
		break;
	case MODE_FACTOR:
		print_factor(&panel);
		break;
	case MODE_SECRET:
	default:
		print_field(panel.password);
		break;
	}
	fflush(stdout);

	return 0;
}
