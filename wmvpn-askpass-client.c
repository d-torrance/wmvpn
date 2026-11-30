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

#include <glib-unix.h>
#include <signal.h>
#include <string.h>
#include <unistd.h>

#include "wmvpn-askpass-client.h"

struct WmvpnAskpass {
	WmvpnAskpassFunc callback;
	gpointer user_data;
	GString *output;
	GPid pid;
	guint child_watch, io_watch;
	gint status;
	gboolean exited, cancelled;
};

/* wmvpn-askpass is normally installed next to wmvpn, so look beside whatever
   binary is running.  That is what makes an uninstalled build in a source
   directory work, and it survives a relocated install. */
static char *sibling_askpass(void)
{
	char *exe, *dir, *path;

	exe = g_file_read_link("/proc/self/exe", NULL);
	if (!exe)
		return NULL;

	dir = g_path_get_dirname(exe);
	path = g_build_filename(dir, "wmvpn-askpass", NULL);
	g_free(exe);
	g_free(dir);

	if (g_file_test(path, G_FILE_TEST_IS_EXECUTABLE))
		return path;

	g_free(path);

	return NULL;
}

/* Unlike wmnm, there is no falling back on $SSH_ASKPASS: the credentials and
   second factor prompts are a protocol of our own that no generic helper
   speaks. */
static char *find_askpass(void)
{
	const char *env;
	char *path;

	env = g_getenv("WMVPN_ASKPASS");
	if (env && *env)
		return g_strdup(env);

	path = sibling_askpass();
	if (path)
		return path;

#ifdef WMVPN_ASKPASS_PATH
	if (g_file_test(WMVPN_ASKPASS_PATH, G_FILE_TEST_IS_EXECUTABLE))
		return g_strdup(WMVPN_ASKPASS_PATH);
#endif

	return g_find_program_in_path("wmvpn-askpass");
}

/* Only called once the pipe is closed and the child reaped, so there are no
   watches left to remove. */
static void askpass_free(WmvpnAskpass *askpass)
{
	g_spawn_close_pid(askpass->pid);

	/* Best effort: do not leave the secret lying around in freed heap. */
	memset(askpass->output->str, 0, askpass->output->allocated_len);
	g_string_free(askpass->output, TRUE);
	g_free(askpass);
}

static void wipe_lines(char **lines)
{
	char **line;

	for (line = lines; line && *line; line++)
		memset(*line, 0, strlen(*line));

	g_strfreev(lines);
}

/* The helper's exit and the end of its output can arrive in either order;
   only once both have been seen is the answer complete. */
static void maybe_finish(WmvpnAskpass *askpass)
{
	char **lines = NULL;

	if (!askpass->exited || askpass->io_watch)
		return;

	if (askpass->cancelled) {
		askpass_free(askpass);
		return;
	}

	if (g_spawn_check_wait_status(askpass->status, NULL)) {
		/* Drop only the final newline: an empty answer is still an
		   answer. */
		if (askpass->output->len > 0 &&
		    askpass->output->str[askpass->output->len - 1] == '\n')
			g_string_truncate(askpass->output,
					  askpass->output->len - 1);
		lines = g_strsplit(askpass->output->str, "\n", -1);
	}

	askpass->callback(lines, askpass->user_data);
	wipe_lines(lines);
	askpass_free(askpass);
}

static gboolean on_askpass_output(gint fd, GIOCondition condition,
				  gpointer user_data)
{
	WmvpnAskpass *askpass = user_data;
	char buffer[256];
	gssize n;

	if (condition & G_IO_IN) {
		n = read(fd, buffer, sizeof(buffer));
		if (n > 0) {
			g_string_append_len(askpass->output, buffer, n);
			memset(buffer, 0, sizeof(buffer));
			return G_SOURCE_CONTINUE;
		}
	}

	close(fd);
	askpass->io_watch = 0;
	maybe_finish(askpass);

	return G_SOURCE_REMOVE;
}

static void on_askpass_exit(GPid pid, gint status, gpointer user_data)
{
	WmvpnAskpass *askpass = user_data;

	(void)pid;

	askpass->child_watch = 0;
	askpass->status = status;
	askpass->exited = TRUE;
	maybe_finish(askpass);
}

WmvpnAskpass *wmvpn_askpass_run(const char *const *args,
				WmvpnAskpassFunc callback, gpointer user_data)
{
	WmvpnAskpass *askpass;
	GPtrArray *argv;
	char *helper;
	GError *error = NULL;
	GPid pid;
	gint out_fd;
	gboolean spawned;

	helper = find_askpass();
	if (!helper) {
		g_message("wmvpn: no askpass helper found; install "
			  "wmvpn-askpass next to wmvpn, or set "
			  "$WMVPN_ASKPASS");
		return NULL;
	}

	argv = g_ptr_array_new();
	g_ptr_array_add(argv, helper);
	for (; args && *args; args++)
		g_ptr_array_add(argv, (char *)*args);
	g_ptr_array_add(argv, NULL);

	/* The secret comes back on stdout.  It must never be passed on the
	   command line or in the environment, both of which are readable by
	   other processes through /proc. */
	spawned = g_spawn_async_with_pipes(NULL, (char **)argv->pdata, NULL,
					   G_SPAWN_DO_NOT_REAP_CHILD, NULL,
					   NULL, &pid, NULL, &out_fd, NULL,
					   &error);
	g_ptr_array_free(argv, TRUE);
	if (!spawned) {
		g_message("wmvpn: could not run %s: %s", helper,
			  error->message);
		g_clear_error(&error);
		g_free(helper);
		return NULL;
	}
	g_free(helper);

	askpass = g_new0(WmvpnAskpass, 1);
	askpass->callback = callback;
	askpass->user_data = user_data;
	askpass->output = g_string_new(NULL);
	askpass->pid = pid;
	askpass->io_watch = g_unix_fd_add(out_fd, G_IO_IN | G_IO_HUP,
					  on_askpass_output, askpass);
	askpass->child_watch = g_child_watch_add(pid, on_askpass_exit, askpass);

	return askpass;
}

void wmvpn_askpass_cancel(WmvpnAskpass *askpass)
{
	if (!askpass || askpass->cancelled)
		return;

	askpass->cancelled = TRUE;

	/* Leave both watches in place so that the pipe is drained and closed
	   and the process reaped; maybe_finish() then frees the request
	   without calling back. */
	if (askpass->pid)
		kill(askpass->pid, SIGTERM);
}
