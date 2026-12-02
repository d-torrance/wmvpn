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
#include <stdlib.h>
#include <string.h>

#include "wmvpn.h"
#include "wmvpn-gp.h"
#include "wmvpn-loop.h"
#include "wmvpn-nm.h"
#include "wmvpn-ui.h"

#define DEFAULT_INTERVAL 5

static const VpnBackend *backend;
static UiButton button_held;

/* Behave like any other push button: act on release, and only if the
   pointer is still over it, so a press can be abandoned by sliding off. */
static void button_press(int button, int state, int x, int y)
{
	(void)state;

	if (button != Button1)
		return;

	button_held = wmvpn_ui_button_at(x, y);
	wmvpn_ui_set_pressed(button_held);
}

static void motion(int x, int y)
{
	if (button_held)
		wmvpn_ui_set_pressed(wmvpn_ui_button_at(x, y) == button_held ?
				     button_held : UI_BUTTON_NONE);
}

static void button_release(int button, int state, int x, int y)
{
	UiButton held = button_held;

	(void)state;

	if (button != Button1 || !held)
		return;

	button_held = UI_BUTTON_NONE;
	wmvpn_ui_set_pressed(UI_BUTTON_NONE);

	if (wmvpn_ui_button_at(x, y) != held ||
	    !wmvpn_ui_button_enabled(held))
		return;

	if (held == UI_BUTTON_CONNECT)
		backend->connect();
	else
		backend->stop();
}

/* libdockapp calls this when our window is destroyed.  Without a non-NULL
   destroy callback it does not even select StructureNotifyMask. */
static void destroy(void)
{
	wmvpn_loop_quit();
}

static FactorMode parse_factor(const char *factor)
{
	if (!factor || strcmp(factor, "push") == 0)
		return FACTOR_PUSH;
	if (strcmp(factor, "phone") == 0)
		return FACTOR_PHONE;
	if (strcmp(factor, "ask") == 0)
		return FACTOR_ASK;

	DAError("--factor must be push, phone or ask, not \"%s\"", factor);

	return FACTOR_PUSH;
}

/* The NetworkManager backend, if it was asked for or there is a VPN for it
   to drive; NULL to fall back on GlobalProtect's client. */
static const VpnBackend *nm_backend(const char *name, const char *connection,
				    gboolean gp_options)
{
	const VpnBackend *nm;
	GError *error = NULL;

	if (name && strcmp(name, "nm") != 0) {
		if (strcmp(name, "globalprotect") != 0)
			DAError("--backend must be nm or globalprotect, not "
				"\"%s\"", name);
		return NULL;
	}
	if (!name && !connection && gp_options)
		return NULL;

	nm = wmvpn_nm_backend(connection, wmvpn_ui_render, &error);
	if (!nm && (name || connection))
		DAError("%s", error->message);
	g_clear_error(&error);

	return nm;
}

int main(int argc, char *argv[])
{
	DACallbacks callbacks = {destroy, button_press, button_release,
				 motion, NULL, NULL, NULL};
	char *backend_name = NULL, *connection = NULL, *interface = NULL;
	char *portal = NULL, *username = NULL, *factor = NULL, *gp = NULL;
	int interval = DEFAULT_INTERVAL;
	DAProgramOption options[] = {
		{"-b", "--backend", "nm or globalprotect (default: "
		 "NetworkManager if it has a VPN, else GlobalProtect)",
		 DOString, False, {&backend_name}},
		{"-c", "--connection", "NetworkManager connection, by name or "
		 "UUID (default: the first VPN)", DOString, False,
		 {&connection}},
		{"-n", "--interface", "the tunnel's network interface "
		 "(default: the backend's)", DOString, False, {&interface}},
		{"-p", "--portal", "GlobalProtect portal to connect to "
		 "(default: the one it last used)", DOString, False,
		 {&portal}},
		{"-u", "--username", "GlobalProtect username to log in as",
		 DOString, False, {&username}},
		{"-f", "--factor", "GlobalProtect second factor: push, phone "
		 "or ask (default: push)", DOString, False, {&factor}},
		{"-i", "--interval", "seconds between GlobalProtect status "
		 "checks (default: 5)", DONatural, False, {&interval}},
		{"-g", "--gp", "the GlobalProtect client "
		 "(default: globalprotect)", DOString, False, {&gp}},
	};
	GpConfig config;

	DAParseArguments(argc, argv, options, G_N_ELEMENTS(options),
			 "VPN frontend as a Window Maker dockapp",
			 PACKAGE_STRING);

	backend = nm_backend(backend_name, connection,
			     portal || username || factor || gp);
	if (!backend) {
		config.gp = gp ? gp : "globalprotect";
		config.portal = portal;
		config.username = username;
		config.factor = parse_factor(factor);
		config.interval = interval > 0 ? interval : DEFAULT_INTERVAL;
		backend = wmvpn_gp_backend(&config, wmvpn_ui_render);
	}

	DAInitialize(NULL, PACKAGE_NAME, DOCKAPP_WIDTH, DOCKAPP_HEIGHT,
		     argc, argv);
	DASetCallbacks(&callbacks);

	wmvpn_ui_init(backend, interface);
	wmvpn_ui_render();
	DAShow();

	/* DASetCallbacks() above is what calls XSelectInput(), so it is still
	   required even though we do not use libdockapp's event loop. */
	wmvpn_loop_attach_x_source(DADisplay);
	wmvpn_loop_run();

	backend->shutdown();

	return EXIT_SUCCESS;
}
