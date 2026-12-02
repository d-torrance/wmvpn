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

/* Drives a VPN through NetworkManager, which covers its VPN plugins
 * (OpenVPN, and openconnect for AnyConnect, GlobalProtect and others) and
 * WireGuard.  Activating a connection needs no privileges beyond a local
 * session, under NetworkManager's default polkit rules.
 */

#include <NetworkManager.h>
#include <arpa/inet.h>
#include <ifaddrs.h>
#include <string.h>

#include "wmvpn-nm.h"
#include "wmvpn-nm-agent.h"

static NMClient *client;
static NMSecretAgentOld *agent;
static char *wanted;			/* name or UUID, or NULL for any VPN */
static VpnChangedFunc changed;

static NMActiveConnection *active;	/* ours, while it is up or coming up */
static VpnState state = VPN_UNKNOWN;
static gint64 connected_since;
static char *interface;			/* looked up once connected */

/* From asking NetworkManager to connect until it has answered. */
static gboolean requesting;

/* An attempt of ours lasts until the connection is up or has failed. */
static gboolean attempt_active, failed;

static void update(void);

static gboolean is_vpn(NMConnection *connection)
{
	const char *type = nm_connection_get_connection_type(connection);

	return g_strcmp0(type, NM_SETTING_VPN_SETTING_NAME) == 0 ||
		g_strcmp0(type, NM_SETTING_WIREGUARD_SETTING_NAME) == 0;
}

static NMConnection *find_connection(void)
{
	const GPtrArray *all = nm_client_get_connections(client);
	NMConnection *connection;
	guint i;

	for (i = 0; i < all->len; i++) {
		connection = all->pdata[i];
		if (wanted ? g_strcmp0(nm_connection_get_id(connection),
				       wanted) == 0 ||
		    g_strcmp0(nm_connection_get_uuid(connection),
			      wanted) == 0 : is_vpn(connection))
			return connection;
	}

	return NULL;
}

static NMActiveConnection *find_active(NMConnection *connection)
{
	const GPtrArray *all = nm_client_get_active_connections(client);
	NMActiveConnection *a;
	guint i;

	if (!connection)
		return NULL;

	for (i = 0; i < all->len; i++) {
		a = all->pdata[i];
		if (g_strcmp0(nm_active_connection_get_uuid(a),
			      nm_connection_get_uuid(connection)) == 0)
			return a;
	}

	return NULL;
}

static void on_change(gpointer object, gpointer arg, gpointer user_data)
{
	(void)object;
	(void)arg;
	(void)user_data;

	update();
}

static void track(NMActiveConnection *a)
{
	if (a == active)
		return;

	if (active) {
		g_signal_handlers_disconnect_by_func(active, on_change, NULL);
		g_object_unref(active);
	}

	active = a ? g_object_ref(a) : NULL;
	if (active) {
		g_signal_connect(active, "notify::" NM_ACTIVE_CONNECTION_STATE,
				 G_CALLBACK(on_change), NULL);
		if (NM_IS_VPN_CONNECTION(active))
			g_signal_connect(active,
					 "notify::" NM_VPN_CONNECTION_VPN_STATE,
					 G_CALLBACK(on_change), NULL);
	}
}

static VpnState current_state(void)
{
	if (!nm_client_get_nm_running(client) || !find_connection())
		return VPN_UNKNOWN;

	switch (active ? nm_active_connection_get_state(active)
		: NM_ACTIVE_CONNECTION_STATE_UNKNOWN) {
	case NM_ACTIVE_CONNECTION_STATE_ACTIVATING:
		if (NM_IS_VPN_CONNECTION(active) &&
		    nm_vpn_connection_get_vpn_state(NM_VPN_CONNECTION(active))
		    == NM_VPN_CONNECTION_STATE_NEED_AUTH)
			return VPN_AUTH;
		return VPN_CONNECTING;
	case NM_ACTIVE_CONNECTION_STATE_ACTIVATED:
		return VPN_CONNECTED;
	case NM_ACTIVE_CONNECTION_STATE_DEACTIVATING:
		return VPN_DISCONNECTING;
	default:
		if (requesting)
			return VPN_CONNECTING;
		return failed ? VPN_ERROR : VPN_DISCONNECTED;
	}
}

static void update(void)
{
	VpnState new_state;

	track(find_active(find_connection()));
	new_state = current_state();

	/* An attempt from anywhere supersedes the one that failed. */
	if (new_state == VPN_CONNECTING || new_state == VPN_AUTH ||
	    new_state == VPN_CONNECTED)
		failed = FALSE;

	if (attempt_active && new_state == VPN_CONNECTED) {
		attempt_active = FALSE;
	} else if (attempt_active && new_state == VPN_DISCONNECTED) {
		attempt_active = FALSE;
		failed = TRUE;
		new_state = VPN_ERROR;
	}

	if (new_state != VPN_CONNECTED) {
		connected_since = 0;
		g_clear_pointer(&interface, g_free);
	} else if (state != VPN_CONNECTED) {
		connected_since = g_get_monotonic_time();
	}

	if (new_state != state)
		g_debug("state %d -> %d", state, new_state);
	state = new_state;
	if (changed)
		changed();
}

/* The interface that has one of the addresses NetworkManager gave the
   tunnel.  A plugin's tunnel device is not one NetworkManager reports as
   the connection's own. */
static char *interface_with_address(NMIPConfig *config)
{
	char buffer[INET6_ADDRSTRLEN], *name = NULL;
	struct ifaddrs *all, *ifa;
	const GPtrArray *addresses;
	const void *bytes;
	NMIPAddress *address;
	guint i;
	int family;

	if (!config || getifaddrs(&all) < 0)
		return NULL;

	addresses = nm_ip_config_get_addresses(config);
	for (i = 0; i < addresses->len && !name; i++) {
		address = addresses->pdata[i];
		family = nm_ip_address_get_family(address);
		for (ifa = all; ifa && !name; ifa = ifa->ifa_next) {
			if (!ifa->ifa_addr || ifa->ifa_addr->sa_family != family)
				continue;
			bytes = family == AF_INET ?
				(const void *)&((struct sockaddr_in *)
						ifa->ifa_addr)->sin_addr :
				(const void *)&((struct sockaddr_in6 *)
						ifa->ifa_addr)->sin6_addr;
			if (inet_ntop(family, bytes, buffer, sizeof(buffer)) &&
			    strcmp(buffer,
				   nm_ip_address_get_address(address)) == 0)
				name = g_strdup(ifa->ifa_name);
		}
	}
	freeifaddrs(all);

	return name;
}

static char *find_interface(void)
{
	const GPtrArray *devices;
	char *name;

	if (!NM_IS_VPN_CONNECTION(active)) {
		devices = nm_active_connection_get_devices(active);
		return devices->len ?
			g_strdup(nm_device_get_ip_iface(devices->pdata[0])) :
			NULL;
	}

	name = interface_with_address(nm_active_connection_get_ip4_config(
					      active));
	if (!name)
		name = interface_with_address(
			nm_active_connection_get_ip6_config(active));

	return name;
}

static const char *nm_name(void)
{
	NMConnection *connection = find_connection();

	return connection ? nm_connection_get_id(connection) : wanted;
}

static VpnState nm_state(void)
{
	return state;
}

static gint64 nm_connected_since(void)
{
	return connected_since;
}

static const char *nm_interface(void)
{
	if (state == VPN_CONNECTED && !interface)
		interface = find_interface();

	return interface;
}

static gboolean nm_can_connect(void)
{
	return !requesting &&
		(state == VPN_DISCONNECTED || state == VPN_ERROR);
}

static gboolean nm_can_stop(void)
{
	return active && (state == VPN_CONNECTING || state == VPN_AUTH ||
			  state == VPN_CONNECTED);
}

static void activated(GObject *source, GAsyncResult *result,
		      gpointer user_data)
{
	NMActiveConnection *a;
	GError *error = NULL;

	(void)user_data;

	requesting = FALSE;
	a = nm_client_activate_connection_finish(NM_CLIENT(source), result,
						 &error);
	if (a) {
		g_object_unref(a);
	} else {
		g_message("wmvpn: could not connect: %s", error->message);
		g_error_free(error);
		attempt_active = FALSE;
		failed = TRUE;
	}

	update();
}

static void nm_connect(void)
{
	if (!nm_can_connect())
		return;

	requesting = TRUE;
	attempt_active = TRUE;
	failed = FALSE;
	nm_client_activate_connection_async(client, find_connection(), NULL,
					    NULL, NULL, activated, NULL);
	update();
}

static void deactivated(GObject *source, GAsyncResult *result,
			gpointer user_data)
{
	GError *error = NULL;

	(void)user_data;

	if (!nm_client_deactivate_connection_finish(NM_CLIENT(source), result,
						    &error)) {
		g_message("wmvpn: could not disconnect: %s", error->message);
		g_error_free(error);
	}

	update();
}

static void nm_stop(void)
{
	if (!nm_can_stop())
		return;

	attempt_active = FALSE;
	nm_client_deactivate_connection_async(client, active, NULL,
					      deactivated, NULL);
}

/* Without the agent, a dialog it has open could not be answered anyway. */
static void nm_shutdown(void)
{
	g_clear_object(&agent);
}

static const VpnBackend backend = {
	nm_name, nm_state, nm_connected_since, nm_interface, nm_can_connect,
	nm_can_stop, nm_connect, nm_stop, nm_shutdown
};

const VpnBackend *wmvpn_nm_backend(const char *connection,
				   VpnChangedFunc changed_func, GError **error)
{
	GError *agent_error = NULL;

	client = nm_client_new(NULL, error);
	if (!client)
		return NULL;

	wanted = g_strdup(connection);
	if (!nm_client_get_nm_running(client) || !find_connection()) {
		if (!nm_client_get_nm_running(client))
			g_set_error(error, G_IO_ERROR, G_IO_ERROR_NOT_FOUND,
				    "NetworkManager is not running");
		else if (wanted)
			g_set_error(error, G_IO_ERROR, G_IO_ERROR_NOT_FOUND,
				    "NetworkManager has no connection \"%s\"",
				    wanted);
		else
			g_set_error(error, G_IO_ERROR, G_IO_ERROR_NOT_FOUND,
				    "NetworkManager has no VPN connections");
		g_clear_pointer(&wanted, g_free);
		g_clear_object(&client);
		return NULL;
	}

	agent = wmvpn_nm_agent_new(&agent_error);
	if (!agent) {
		g_message("wmvpn: cannot register as a secret agent: %s",
			  agent_error->message);
		g_error_free(agent_error);
	}

	g_signal_connect(client, "notify::" NM_CLIENT_NM_RUNNING,
			 G_CALLBACK(on_change), NULL);
	g_signal_connect(client, "notify::" NM_CLIENT_ACTIVE_CONNECTIONS,
			 G_CALLBACK(on_change), NULL);
	g_signal_connect(client, NM_CLIENT_CONNECTION_ADDED,
			 G_CALLBACK(on_change), NULL);
	g_signal_connect(client, NM_CLIENT_CONNECTION_REMOVED,
			 G_CALLBACK(on_change), NULL);

	/* Only report changes from here on: the dock is not up yet. */
	update();
	changed = changed_func;

	return &backend;
}
