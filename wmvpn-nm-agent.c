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

/* Each VPN plugin names an authentication dialog in its .name file, which
 * knows that VPN's login, however many steps it takes.  It is run as
 *
 *   AUTH-DIALOG -u UUID -n NAME -s SERVICE [-i] [-r] [-t HINT]...
 *
 * and is given the connection's data and secrets on standard input:
 *
 *   DATA_KEY=key\nDATA_VAL=value\n\n ... SECRET_KEY=... DONE\n\n
 *
 * It prints the secrets as alternate lines of key and value, ending with an
 * empty line, and then waits for QUIT\n\n before exiting.
 */

#include <gio/gio.h>
#include <string.h>

#include "wmvpn-nm-agent.h"

typedef struct {
	NMSecretAgentOld parent;
	GList *requests;
} WmvpnNmAgent;

typedef struct {
	NMSecretAgentOldClass parent_class;
} WmvpnNmAgentClass;

GType wmvpn_nm_agent_get_type(void);

G_DEFINE_TYPE(WmvpnNmAgent, wmvpn_nm_agent, NM_TYPE_SECRET_AGENT_OLD)

typedef struct {
	WmvpnNmAgent *agent;
	NMConnection *connection;
	char *path, *setting_name;
	NMSecretAgentOldGetSecretsFunc callback;
	gpointer user_data;

	GSubprocess *dialog;
	GDataInputStream *output;
	GCancellable *cancellable;
	char *key;			/* read, waiting for its value */
	GVariantBuilder secrets;
} Request;

static void request_free(Request *r)
{
	r->agent->requests = g_list_remove(r->agent->requests, r);

	g_cancellable_cancel(r->cancellable);
	g_object_unref(r->cancellable);
	g_clear_object(&r->output);
	if (r->dialog) {
		g_subprocess_force_exit(r->dialog);
		g_object_unref(r->dialog);
	}

	g_object_unref(r->connection);
	g_free(r->path);
	g_free(r->setting_name);
	g_free(r->key);
	g_variant_builder_clear(&r->secrets);
	g_free(r);
}

static void request_fail(Request *r, NMSecretAgentError code,
			 const char *message)
{
	GError *error = g_error_new_literal(NM_SECRET_AGENT_ERROR, code,
					    message);

	r->callback(NM_SECRET_AGENT_OLD(r->agent), r->connection, NULL, error,
		    r->user_data);
	g_error_free(error);
	request_free(r);
}

/* Hand over what the dialog printed, as {"vpn": {"secrets": {...}}}. */
static void request_done(Request *r)
{
	GOutputStream *input = g_subprocess_get_stdin_pipe(r->dialog);
	GVariantBuilder setting, connection;

	/* Let the dialog go. */
	g_output_stream_write_all(input, "QUIT\n\n", 6, NULL, NULL, NULL);
	g_output_stream_close(input, NULL, NULL);
	g_clear_object(&r->dialog);

	g_variant_builder_init(&setting, G_VARIANT_TYPE("a{sv}"));
	g_variant_builder_add(&setting, "{sv}", NM_SETTING_VPN_SECRETS,
			      g_variant_builder_end(&r->secrets));
	g_variant_builder_init(&connection, NM_VARIANT_TYPE_CONNECTION);
	g_variant_builder_add(&connection, "{sa{sv}}", r->setting_name,
			      &setting);

	r->callback(NM_SECRET_AGENT_OLD(r->agent), r->connection,
		    g_variant_builder_end(&connection), NULL, r->user_data);
	request_free(r);
}

static void read_line(Request *r);

static void line_read(GObject *source, GAsyncResult *result,
		      gpointer user_data)
{
	Request *r = user_data;
	GError *error = NULL;
	char *line;

	line = g_data_input_stream_read_line_finish_utf8(
		G_DATA_INPUT_STREAM(source), result, NULL, &error);
	if (g_error_matches(error, G_IO_ERROR, G_IO_ERROR_CANCELLED)) {
		g_error_free(error);	/* r has already been freed */
		return;
	}
	g_clear_error(&error);

	if (!line) {
		/* The dialog exited without printing anything, which is
		   how the user cancelling it looks. */
		request_fail(r, NM_SECRET_AGENT_ERROR_USER_CANCELED,
			     "the authentication dialog was cancelled");
		return;
	}

	if (r->key) {
		g_variant_builder_add(&r->secrets, "{ss}", r->key, line);
		g_clear_pointer(&r->key, g_free);
	} else if (*line) {
		r->key = line;
		line = NULL;
	} else {
		g_free(line);
		request_done(r);
		return;
	}

	g_free(line);
	read_line(r);
}

static void read_line(Request *r)
{
	g_data_input_stream_read_line_async(r->output, G_PRIORITY_DEFAULT,
					    r->cancellable, line_read, r);
}

static void add_item(GString *input, const char *kind, const char *key,
		     const char *value)
{
	g_string_append_printf(input, "%s_KEY=%s\n%s_VAL=%s\n\n", kind, key,
			       kind, value);
}

static void add_data(const char *key, const char *value, gpointer input)
{
	add_item(input, "DATA", key, value);
}

static void add_secret(const char *key, const char *value, gpointer input)
{
	add_item(input, "SECRET", key, value);
}

/* The plugin's dialog, and whether it understands hints. */
static char *auth_dialog(const char *service, gboolean *hints)
{
	GSList *plugins = nm_vpn_plugin_info_list_load();
	NMVpnPluginInfo *info;
	char *dialog = NULL;

	info = nm_vpn_plugin_info_list_find_by_service(plugins, service);
	if (info) {
		dialog = g_strdup(nm_vpn_plugin_info_lookup_property(
					  info, "GNOME", "auth-dialog"));
		*hints = nm_vpn_plugin_info_supports_hints(info);
	}
	g_slist_free_full(plugins, g_object_unref);

	return dialog;
}

static GSubprocess *start_dialog(NMConnection *connection,
				 NMSettingVpn *vpn, const char **hints,
				 NMSecretAgentGetSecretsFlags flags,
				 GError **error)
{
	const char *service = nm_setting_vpn_get_service_type(vpn);
	GPtrArray *argv = g_ptr_array_new_with_free_func(g_free);
	GSubprocess *dialog = NULL;
	gboolean supports_hints = FALSE;
	GString *input;
	char *path;

	path = auth_dialog(service, &supports_hints);
	if (!path) {
		g_set_error(error, NM_SECRET_AGENT_ERROR,
			    NM_SECRET_AGENT_ERROR_NO_SECRETS,
			    "no authentication dialog for %s", service);
		goto out;
	}

	g_ptr_array_add(argv, path);
	g_ptr_array_add(argv, g_strdup("-u"));
	g_ptr_array_add(argv, g_strdup(nm_connection_get_uuid(connection)));
	g_ptr_array_add(argv, g_strdup("-n"));
	g_ptr_array_add(argv, g_strdup(nm_connection_get_id(connection)));
	g_ptr_array_add(argv, g_strdup("-s"));
	g_ptr_array_add(argv, g_strdup(service));
	if (flags & NM_SECRET_AGENT_GET_SECRETS_FLAG_ALLOW_INTERACTION)
		g_ptr_array_add(argv, g_strdup("-i"));
	if (flags & NM_SECRET_AGENT_GET_SECRETS_FLAG_REQUEST_NEW)
		g_ptr_array_add(argv, g_strdup("-r"));
	for (; supports_hints && hints && *hints; hints++) {
		g_ptr_array_add(argv, g_strdup("-t"));
		g_ptr_array_add(argv, g_strdup(*hints));
	}
	g_ptr_array_add(argv, NULL);

	dialog = g_subprocess_newv((const char *const *)argv->pdata,
				   G_SUBPROCESS_FLAGS_STDIN_PIPE |
				   G_SUBPROCESS_FLAGS_STDOUT_PIPE, error);
	if (!dialog)
		goto out;

	/* A few hundred bytes, well within what a pipe buffers. */
	input = g_string_new(NULL);
	nm_setting_vpn_foreach_data_item(vpn, add_data, input);
	nm_setting_vpn_foreach_secret(vpn, add_secret, input);
	g_string_append(input, "DONE\n\n");
	if (!g_output_stream_write_all(g_subprocess_get_stdin_pipe(dialog),
				       input->str, input->len, NULL, NULL,
				       error)) {
		g_subprocess_force_exit(dialog);
		g_clear_object(&dialog);
	}
	g_string_free(input, TRUE);

out:
	g_ptr_array_free(argv, TRUE);

	return dialog;
}

static void get_secrets(NMSecretAgentOld *agent, NMConnection *connection,
			const char *path, const char *setting_name,
			const char **hints, NMSecretAgentGetSecretsFlags flags,
			NMSecretAgentOldGetSecretsFunc callback,
			gpointer user_data)
{
	NMSettingVpn *vpn = nm_connection_get_setting_vpn(connection);
	GSubprocess *dialog;
	GError *error = NULL;
	Request *r;

	if (!vpn || strcmp(setting_name, NM_SETTING_VPN_SETTING_NAME) != 0) {
		error = g_error_new_literal(NM_SECRET_AGENT_ERROR,
					    NM_SECRET_AGENT_ERROR_NO_SECRETS,
					    "wmvpn only asks for VPN secrets");
		callback(agent, connection, NULL, error, user_data);
		g_error_free(error);
		return;
	}

	dialog = start_dialog(connection, vpn, hints, flags, &error);
	if (!dialog) {
		g_message("wmvpn: %s", error->message);
		callback(agent, connection, NULL, error, user_data);
		g_error_free(error);
		return;
	}

	r = g_new0(Request, 1);
	r->agent = (WmvpnNmAgent *)agent;
	r->connection = g_object_ref(connection);
	r->path = g_strdup(path);
	r->setting_name = g_strdup(setting_name);
	r->callback = callback;
	r->user_data = user_data;
	r->dialog = dialog;
	r->output = g_data_input_stream_new(
		g_subprocess_get_stdout_pipe(dialog));
	r->cancellable = g_cancellable_new();
	g_variant_builder_init(&r->secrets, G_VARIANT_TYPE("a{ss}"));
	r->agent->requests = g_list_prepend(r->agent->requests, r);

	read_line(r);
}

static void cancel_get_secrets(NMSecretAgentOld *agent, const char *path,
			       const char *setting_name)
{
	WmvpnNmAgent *self = (WmvpnNmAgent *)agent;
	GList *l;
	Request *r;

	for (l = self->requests; l; l = l->next) {
		r = l->data;
		if (strcmp(r->path, path) == 0 &&
		    strcmp(r->setting_name, setting_name) == 0) {
			request_fail(r, NM_SECRET_AGENT_ERROR_AGENT_CANCELED,
				     "cancelled by NetworkManager");
			return;
		}
	}
}

/* Secrets are kept by the plugins' dialogs or not at all, so there is
   nothing to save or delete. */
static void save_secrets(NMSecretAgentOld *agent, NMConnection *connection,
			 const char *path,
			 NMSecretAgentOldSaveSecretsFunc callback,
			 gpointer user_data)
{
	(void)path;

	callback(agent, connection, NULL, user_data);
}

static void delete_secrets(NMSecretAgentOld *agent, NMConnection *connection,
			   const char *path,
			   NMSecretAgentOldDeleteSecretsFunc callback,
			   gpointer user_data)
{
	(void)path;

	callback(agent, connection, NULL, user_data);
}

static void dispose(GObject *object)
{
	WmvpnNmAgent *self = (WmvpnNmAgent *)object;

	while (self->requests)
		request_fail(self->requests->data,
			     NM_SECRET_AGENT_ERROR_AGENT_CANCELED,
			     "wmvpn is exiting");

	G_OBJECT_CLASS(wmvpn_nm_agent_parent_class)->dispose(object);
}

static void wmvpn_nm_agent_init(WmvpnNmAgent *self)
{
	(void)self;
}

static void wmvpn_nm_agent_class_init(WmvpnNmAgentClass *klass)
{
	NMSecretAgentOldClass *agent_class = NM_SECRET_AGENT_OLD_CLASS(klass);

	G_OBJECT_CLASS(klass)->dispose = dispose;
	agent_class->get_secrets = get_secrets;
	agent_class->cancel_get_secrets = cancel_get_secrets;
	agent_class->save_secrets = save_secrets;
	agent_class->delete_secrets = delete_secrets;
}

NMSecretAgentOld *wmvpn_nm_agent_new(GError **error)
{
	return g_initable_new(wmvpn_nm_agent_get_type(), NULL, error,
			      NM_SECRET_AGENT_OLD_IDENTIFIER, "wmvpn",
			      NM_SECRET_AGENT_OLD_CAPABILITIES,
			      NM_SECRET_AGENT_CAPABILITY_VPN_HINTS, NULL);
}
