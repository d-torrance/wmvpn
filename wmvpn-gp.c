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

/* Drives Palo Alto's globalprotect command line client.
 *
 * The client reads its answers from a terminal and turns echo off for the
 * password, so it is run on a pseudo-terminal rather than with pipes.  Its
 * prompts are recognised by what they say: anything that ends in a colon or
 * question mark and is followed by a pause is taken to be waiting for input.
 * Username, password and the second factor challenge ("Choose a secondary
 * factor from ('push', 'phone') or enter passcode:") are answered from the
 * dialog or from our defaults; anything else is shown to the user verbatim.
 *
 * Between attempts, "globalprotect show --status" is polled so that the dock
 * follows changes made elsewhere: the GlobalProtect GUI, a dropped network,
 * a suspend.
 */

#include <errno.h>
#include <gio/gio.h>
#include <glib-unix.h>
#include <pty.h>
#include <signal.h>
#include <string.h>
#include <termios.h>
#include <unistd.h>

#include "wmvpn-gp.h"
#include "wmvpn-askpass-client.h"

/* How long output must stay quiet before trailing text is taken to be a
   prompt rather than the first half of a line still on its way. */
#define PROMPT_QUIET_MS 300

/* How often to poll while a connection is settling. */
#define FAST_POLL_SECONDS 1

/* Give up on a "show --status" that has not answered by then. */
#define POLL_TIMEOUT_SECONDS 15

typedef enum {
	SESSION_CONNECT,
	SESSION_DISCONNECT
} SessionKind;

typedef enum {
	PROMPT_USERNAME,
	PROMPT_PASSWORD,
	PROMPT_FACTOR,
	PROMPT_OTHER
} PromptKind;

typedef struct {
	SessionKind kind;
	GPid pid;
	int fd;
	guint io_watch, child_watch, quiet_timer;
	gboolean exited, cancelled;

	GString *partial;		/* output since the last newline */
	char *prompt;			/* text that may be waiting for input */
	gboolean in_escape;		/* inside an ANSI escape sequence */

	WmvpnAskpass *askpass;
	PromptKind waiting;		/* what the open dialog will answer */

	/* Answers collected by the credentials dialog ahead of the prompts
	   that will ask for them. */
	char *username, *password, *factor;
	guint password_prompts, factor_prompts;
} Session;

static GpConfig config;
static VpnChangedFunc changed;
static VpnState state = VPN_UNKNOWN;
static Session *session;
static char *gp_path;

static guint poll_timer, poll_watchdog;
static GSubprocess *poll_proc;

/* "show --details" is asked once per connection for how long the tunnel has
   been up, in case it was up before we were started. */
static GSubprocess *details_proc;
static gint64 connected_since;

/* A connection attempt lasts from the click until a poll reports Connected
   or Disconnected, which may be some time after the client has exited. */
static gboolean attempt_active;
static gboolean attempt_auto_factor;	/* push or phone sent unasked */

/* The last push or phone call failed, so let the user pick next time. */
static gboolean factor_failed;

static void start_poll(void);
static void start_details(void);
static void session_start(SessionKind kind);

static void notify(void)
{
	if (changed)
		changed();
}

static void set_state(VpnState new_state)
{
	if (new_state == state)
		return;

	g_debug("state %d -> %d", state, new_state);

	if (new_state == VPN_CONNECTED) {
		connected_since = g_get_monotonic_time();
		start_details();
	} else if (state == VPN_CONNECTED) {
		connected_since = 0;
		if (details_proc)
			g_subprocess_force_exit(details_proc);
	}

	state = new_state;
	notify();
}

static VpnState gp_state(void)
{
	return state;
}

static gint64 gp_connected_since(void)
{
	return connected_since;
}

static void wipe(char **secret)
{
	if (*secret) {
		memset(*secret, 0, strlen(*secret));
		g_free(*secret);
		*secret = NULL;
	}
}

/* --- status polling ----------------------------------------------------- */

static gboolean poll_tick(gpointer user_data)
{
	(void)user_data;

	poll_timer = 0;
	start_poll();

	return G_SOURCE_REMOVE;
}

static void schedule_poll(guint seconds)
{
	if (poll_timer)
		g_source_remove(poll_timer);

	poll_timer = g_timeout_add_seconds(seconds, poll_tick, NULL);
}

static gboolean transitional(void)
{
	return attempt_active || state == VPN_CONNECTING ||
		state == VPN_DISCONNECTING;
}

static void apply_status(const char *status)
{
	if (!status) {
		if (state != VPN_ERROR)
			set_state(VPN_UNKNOWN);
	} else if (g_ascii_strcasecmp(status, "Connected") == 0) {
		attempt_active = FALSE;
		factor_failed = FALSE;
		set_state(VPN_CONNECTED);
	} else if (g_ascii_strcasecmp(status, "Disconnected") == 0) {
		if (attempt_active) {
			attempt_active = FALSE;
			if (attempt_auto_factor)
				factor_failed = TRUE;
			set_state(VPN_ERROR);
		} else if (state != VPN_ERROR) {
			set_state(VPN_DISCONNECTED);
		}
	} else {
		/* "Connecting...", "Retrieving configuration..." and the
		   like: one of ours settling, or one started elsewhere. */
		set_state(VPN_CONNECTING);
	}
}

/* The client pads its output to the terminal width, so look for the
   label rather than expecting it at the start. */
static char *parse_field(const char *output, const char *label)
{
	const char *p;
	char *value, *end;

	p = output ? strstr(output, label) : NULL;
	if (!p)
		return NULL;

	value = g_strdup(p + strlen(label));
	end = strchr(value, '\n');
	if (end)
		*end = '\0';

	return g_strstrip(value);
}

/* Run "globalprotect show WHAT" and collect its output. */
static GSubprocess *run_show(const char *what, GAsyncReadyCallback done)
{
	GSubprocess *proc;
	GError *error = NULL;

	proc = g_subprocess_new(G_SUBPROCESS_FLAGS_STDOUT_PIPE |
				G_SUBPROCESS_FLAGS_STDERR_SILENCE |
				G_SUBPROCESS_FLAGS_STDIN_PIPE, &error,
				gp_path, "show", what, NULL);
	if (!proc) {
		g_message("wmvpn: could not run %s: %s", gp_path,
			  error->message);
		g_clear_error(&error);
		return NULL;
	}

	g_subprocess_communicate_utf8_async(proc, NULL, NULL, done, NULL);

	return proc;
}

/* Fetch the output of a run_show() that has finished. */
static char *show_output(GObject *source, GAsyncResult *result)
{
	char *out = NULL;
	GError *error = NULL;

	if (!g_subprocess_communicate_utf8_finish(G_SUBPROCESS(source),
						  result, &out, NULL,
						  &error)) {
		g_debug("show failed: %s", error->message);
		g_clear_error(&error);
	}

	return out;
}

static void poll_done(GObject *source, GAsyncResult *result,
		      gpointer user_data)
{
	char *out = show_output(source, result), *status;

	(void)user_data;

	if (poll_watchdog) {
		g_source_remove(poll_watchdog);
		poll_watchdog = 0;
	}
	g_clear_object(&poll_proc);

	/* An attempt may have begun while this poll was out; its answer
	   predates the click and would only confuse things. */
	if (!session) {
		status = parse_field(out, "status:");
		g_debug("status: %s", status ? status : "(none)");
		apply_status(status);
		g_free(status);
	}
	g_free(out);

	schedule_poll(transitional() ? FAST_POLL_SECONDS : config.interval);
}

static gboolean poll_timed_out(gpointer user_data)
{
	(void)user_data;

	poll_watchdog = 0;
	if (poll_proc)
		g_subprocess_force_exit(poll_proc);

	return G_SOURCE_REMOVE;
}

static void start_poll(void)
{
	if (poll_timer) {
		g_source_remove(poll_timer);
		poll_timer = 0;
	}

	/* Do not talk to the agent over the head of a client that is in the
	   middle of a conversation with it; poll again once it is done. */
	if (session || poll_proc)
		return;

	poll_proc = run_show("--status", poll_done);
	if (!poll_proc) {
		set_state(VPN_UNKNOWN);
		schedule_poll(config.interval);
		return;
	}

	poll_watchdog = g_timeout_add_seconds(POLL_TIMEOUT_SECONDS,
					      poll_timed_out, NULL);
}

static void details_done(GObject *source, GAsyncResult *result,
			 gpointer user_data)
{
	char *out = show_output(source, result), *uptime, *end;
	guint64 seconds;

	(void)user_data;

	g_clear_object(&details_proc);

	uptime = parse_field(out, "Uptime(sec):");
	if (uptime && state == VPN_CONNECTED) {
		seconds = g_ascii_strtoull(uptime, &end, 10);
		if (end != uptime && *end == '\0')
			connected_since = g_get_monotonic_time() -
				(gint64)seconds * G_USEC_PER_SEC;
		notify();
	}
	g_free(uptime);
	g_free(out);
}

/* Called as the state becomes Connected, which only a poll reports, so no
   client is talking to the agent. */
static void start_details(void)
{
	if (!details_proc)
		details_proc = run_show("--details", details_done);
}

/* --- answering prompts -------------------------------------------------- */

static void send_answer(Session *s, const char *answer)
{
	const char *p = answer;
	size_t left = strlen(answer);
	ssize_t n;

	while (left > 0) {
		n = write(s->fd, p, left);
		if (n < 0) {
			if (errno == EINTR || errno == EAGAIN)
				continue;
			g_debug("write to globalprotect: %s",
				g_strerror(errno));
			return;
		}
		p += n;
		left -= n;
	}

	if (write(s->fd, "\n", 1) < 0)
		g_debug("write to globalprotect: %s", g_strerror(errno));
}

static void send_factor(Session *s, const char *factor, gboolean asked)
{
	send_answer(s, factor);

	if (g_ascii_strcasecmp(factor, "push") == 0) {
		attempt_auto_factor = !asked;
		set_state(VPN_PUSH);
	} else if (g_ascii_strcasecmp(factor, "phone") == 0) {
		attempt_auto_factor = !asked;
		set_state(VPN_PHONE);
	} else {
		attempt_auto_factor = FALSE;
		set_state(VPN_PASSCODE);
	}
}

static void session_cancel(Session *s)
{
	if (s->cancelled)
		return;

	s->cancelled = TRUE;

	if (s->askpass) {
		wmvpn_askpass_cancel(s->askpass);
		s->askpass = NULL;
	}

	/* forkpty() makes the client a session leader, so this reaches
	   anything it may have started too. */
	if (!s->exited)
		kill(-s->pid, SIGTERM);
}

static const char *factor_name(void)
{
	return config.factor == FACTOR_PHONE ? "phone" : "push";
}

static const char *portal_title(void)
{
	return config.portal ? config.portal : "GlobalProtect";
}

static void on_dialog(char **lines, gpointer user_data)
{
	Session *s = user_data;

	s->askpass = NULL;

	if (!lines) {
		g_debug("dialog cancelled");
		session_cancel(s);
		return;
	}

	switch (s->waiting) {
	case PROMPT_USERNAME:
	case PROMPT_PASSWORD:
		if (g_strv_length(lines) < 3) {
			session_cancel(s);
			return;
		}
		if (s->waiting == PROMPT_USERNAME) {
			g_free(s->username);
			s->username = g_strdup(lines[0]);
		}
		wipe(&s->password);
		s->password = g_strdup(lines[1]);
		wipe(&s->factor);
		s->factor = g_strdup(lines[2]);

		set_state(VPN_CONNECTING);
		if (s->waiting == PROMPT_USERNAME) {
			send_answer(s, s->username);
		} else {
			send_answer(s, s->password);
			wipe(&s->password);
		}
		break;
	case PROMPT_FACTOR:
		send_factor(s, lines[0] ? lines[0] : "", TRUE);
		break;
	case PROMPT_OTHER:
	default:
		send_answer(s, lines[0] ? lines[0] : "");
		set_state(s->kind == SESSION_CONNECT ? VPN_CONNECTING
			  : VPN_DISCONNECTING);
		break;
	}
}

static void open_dialog(Session *s, PromptKind kind, const char *const *args)
{
	s->waiting = kind;
	s->askpass = wmvpn_askpass_run(args, on_dialog, s);

	if (!s->askpass) {
		session_cancel(s);
		return;
	}

	set_state(VPN_AUTH);
}

/* Asked at the username prompt, the dialog collects everything at once.
   Asked at the password prompt, the username has already gone, so show it
   but do not let it be edited -- or, if globalprotect supplied a saved one
   that we never saw, leave it out altogether. */
static void ask_credentials(Session *s, PromptKind kind, const char *message)
{
	const char *username = s->username ? s->username : config.username;
	const char *args[12];
	int n = 0;

	args[n++] = "--credentials";
	args[n++] = "--title";
	args[n++] = portal_title();
	args[n++] = "--factor";
	args[n++] = factor_name();
	if (username) {
		args[n++] = "--username";
		args[n++] = username;
		if (kind == PROMPT_PASSWORD)
			args[n++] = "--lock-username";
	} else if (kind == PROMPT_PASSWORD) {
		args[n++] = "--no-username";
	}
	if (message) {
		args[n++] = "--message";
		args[n++] = message;
	}
	args[n] = NULL;

	open_dialog(s, kind, args);
}

static void ask_factor(Session *s, const char *message)
{
	const char *args[] = {
		"--factor-only", "--title", portal_title(),
		"--factor", factor_name(),
		message ? "--message" : NULL, message, NULL
	};

	open_dialog(s, PROMPT_FACTOR, args);
}

static void ask_other(Session *s, const char *prompt)
{
	const char *args[] = {
		"--title", portal_title(), prompt, NULL
	};

	open_dialog(s, PROMPT_OTHER, args);
}

static PromptKind classify(const char *prompt)
{
	char *lower = g_ascii_strdown(prompt, -1);
	PromptKind kind;

	if (strstr(lower, "secondary factor") || strstr(lower, "passcode") ||
	    strstr(lower, "'push'"))
		kind = PROMPT_FACTOR;
	else if (strstr(lower, "password"))
		kind = PROMPT_PASSWORD;
	else if (strstr(lower, "user"))
		kind = PROMPT_USERNAME;
	else
		kind = PROMPT_OTHER;

	g_free(lower);

	return kind;
}

static void answer_prompt(Session *s, const char *prompt)
{
	g_debug("prompt: %s", prompt);

	switch (s->kind == SESSION_CONNECT ? classify(prompt) : PROMPT_OTHER) {
	case PROMPT_USERNAME:
		if (s->username || config.username) {
			send_answer(s, s->username ? s->username
				    : config.username);
		} else {
			ask_credentials(s, PROMPT_USERNAME, NULL);
		}
		break;
	case PROMPT_PASSWORD:
		s->password_prompts++;
		if (s->password && s->password_prompts == 1) {
			send_answer(s, s->password);
			wipe(&s->password);
			set_state(VPN_CONNECTING);
		} else {
			ask_credentials(s, PROMPT_PASSWORD,
					s->password_prompts > 1
					? "Login failed.  Try again." : NULL);
		}
		break;
	case PROMPT_FACTOR:
		s->factor_prompts++;
		if (s->factor && s->factor_prompts == 1) {
			send_factor(s, s->factor, TRUE);
			wipe(&s->factor);
		} else if (s->factor_prompts > 1) {
			ask_factor(s, "That did not work.  Try again.");
		} else if (config.factor == FACTOR_ASK || factor_failed) {
			ask_factor(s, factor_failed
				   ? "The last attempt failed." : NULL);
		} else {
			send_factor(s, factor_name(), FALSE);
		}
		break;
	case PROMPT_OTHER:
	default:
		ask_other(s, prompt);
		break;
	}
}

/* --- reading the client's output ---------------------------------------- */

static gboolean looks_like_prompt(const char *text)
{
	size_t len = strlen(text);

	return len > 0 && (text[len - 1] == ':' || text[len - 1] == '?');
}

static gboolean on_quiet(gpointer user_data)
{
	Session *s = user_data;
	char *prompt;

	s->quiet_timer = 0;

	if (s->askpass || s->cancelled || !s->prompt)
		return G_SOURCE_REMOVE;

	prompt = s->prompt;
	s->prompt = NULL;
	g_string_truncate(s->partial, 0);
	answer_prompt(s, prompt);
	g_free(prompt);

	return G_SOURCE_REMOVE;
}

/* Remember the latest text that could be a prompt, and answer it if
   nothing follows within PROMPT_QUIET_MS. */
static void consider_prompt(Session *s, const char *text)
{
	char *trimmed = g_strstrip(g_strdup(text));

	if (s->quiet_timer) {
		g_source_remove(s->quiet_timer);
		s->quiet_timer = 0;
	}
	g_free(s->prompt);
	s->prompt = NULL;

	if (looks_like_prompt(trimmed)) {
		s->prompt = trimmed;
		s->quiet_timer = g_timeout_add(PROMPT_QUIET_MS, on_quiet, s);
	} else {
		g_free(trimmed);
	}
}

static void handle_line(Session *s, const char *line)
{
	char *text = g_strstrip(g_strdup(line));
	char *lower;

	if (*text) {
		g_debug("gp: %s", text);

		/* Once the second factor has been accepted the client
		   reports its progress; reflect that on the dock. */
		lower = g_ascii_strdown(text, -1);
		if ((state == VPN_PUSH || state == VPN_PHONE ||
		     state == VPN_PASSCODE) &&
		    (strstr(lower, "connecting") || strstr(lower, "retriev") ||
		     strstr(lower, "discover")))
			set_state(VPN_CONNECTING);
		g_free(lower);

		consider_prompt(s, text);
	}

	g_free(text);
}

/* Strip carriage returns and ANSI escape sequences, split into lines, and
   keep any unterminated tail for the next read. */
static void feed(Session *s, const char *buffer, gssize n)
{
	gssize i;
	char c;

	for (i = 0; i < n; i++) {
		c = buffer[i];

		if (s->in_escape) {
			/* CSI sequences end in a byte from @ to ~. */
			if (c >= '@' && c <= '~' && c != '[')
				s->in_escape = FALSE;
			continue;
		}

		if (c == '\033') {
			s->in_escape = TRUE;
		} else if (c == '\n') {
			handle_line(s, s->partial->str);
			g_string_truncate(s->partial, 0);
		} else if (c != '\r') {
			g_string_append_c(s->partial, c);
		}
	}

	if (s->partial->len > 0)
		consider_prompt(s, s->partial->str);
}

static void session_free(Session *s)
{
	if (s->quiet_timer)
		g_source_remove(s->quiet_timer);
	if (s->askpass)
		wmvpn_askpass_cancel(s->askpass);
	if (s->fd >= 0)
		close(s->fd);
	g_spawn_close_pid(s->pid);

	g_string_free(s->partial, TRUE);
	g_free(s->prompt);
	g_free(s->username);
	wipe(&s->password);
	wipe(&s->factor);
	g_free(s);
}

/* Both the end of the output and the exit of the client have to be seen
   before the session is over. */
static void session_maybe_end(Session *s)
{
	SessionKind kind = s->kind;
	gboolean cancelled = s->cancelled;

	if (!s->exited || s->io_watch)
		return;

	if (s->partial->len > 0)
		handle_line(s, s->partial->str);

	session = NULL;
	session_free(s);
	notify();			/* what the buttons can do has changed */

	if (kind == SESSION_CONNECT && cancelled) {
		/* The agent may be part way through logging in; tell it to
		   stop as well. */
		attempt_active = FALSE;
		session_start(SESSION_DISCONNECT);
		return;
	}

	/* Whatever the client said, the agent has the final word. */
	start_poll();
}

static gboolean on_output(gint fd, GIOCondition condition,
			  gpointer user_data)
{
	Session *s = user_data;
	char buffer[1024];
	gssize n;

	if (condition & G_IO_IN) {
		n = read(fd, buffer, sizeof(buffer));
		if (n > 0) {
			feed(s, buffer, n);
			return G_SOURCE_CONTINUE;
		}
		if (n < 0 && (errno == EAGAIN || errno == EINTR))
			return G_SOURCE_CONTINUE;
	}

	/* A pty reports EIO rather than end of file once the client and
	   everything it started have closed the terminal. */
	s->io_watch = 0;
	session_maybe_end(s);

	return G_SOURCE_REMOVE;
}

static void on_client_exit(GPid pid, gint status, gpointer user_data)
{
	Session *s = user_data;

	(void)pid;

	g_debug("globalprotect exited with status %d", status);
	s->child_watch = 0;
	s->exited = TRUE;

	if (s->askpass) {
		wmvpn_askpass_cancel(s->askpass);
		s->askpass = NULL;
	}

	session_maybe_end(s);
}

/* A terminal in canonical mode, as a shell would leave it, but without
   echo: there is no one to see it and it would only clutter the output we
   have to read prompts from. */
static void pty_settings(struct termios *tio, struct winsize *ws)
{
	memset(tio, 0, sizeof(*tio));
	tio->c_iflag = ICRNL | IXON;
	tio->c_oflag = OPOST | ONLCR;
	tio->c_cflag = CS8 | CREAD;
	tio->c_lflag = ICANON | ISIG | IEXTEN;
	tio->c_cc[VINTR] = 003;
	tio->c_cc[VQUIT] = 034;
	tio->c_cc[VERASE] = 0177;
	tio->c_cc[VKILL] = 025;
	tio->c_cc[VEOF] = 004;
	tio->c_cc[VMIN] = 1;
	tio->c_cc[VTIME] = 0;
	cfsetispeed(tio, B38400);
	cfsetospeed(tio, B38400);

	memset(ws, 0, sizeof(*ws));
	ws->ws_row = 24;
	ws->ws_col = 200;
}

static void session_start(SessionKind kind)
{
	struct termios tio;
	struct winsize ws;
	GPtrArray *argv;
	char **envp;
	Session *s;
	pid_t pid;
	int fd;

	argv = g_ptr_array_new();
	g_ptr_array_add(argv, gp_path);
	if (kind == SESSION_CONNECT) {
		g_ptr_array_add(argv, "connect");
		if (config.portal) {
			g_ptr_array_add(argv, "--portal");
			g_ptr_array_add(argv, (char *)config.portal);
		}
		if (config.username) {
			g_ptr_array_add(argv, "--username");
			g_ptr_array_add(argv, (char *)config.username);
		}
	} else {
		g_ptr_array_add(argv, "disconnect");
	}
	g_ptr_array_add(argv, NULL);

	/* Everything the child needs is prepared before the fork: only
	   async-signal-safe calls are allowed between fork and exec in a
	   process that may have threads. */
	envp = g_environ_setenv(g_get_environ(), "TERM", "dumb", TRUE);
	pty_settings(&tio, &ws);

	pid = forkpty(&fd, NULL, &tio, &ws);
	if (pid == 0) {
		execve(gp_path, (char **)argv->pdata, envp);
		_exit(127);
	}

	g_ptr_array_free(argv, TRUE);
	g_strfreev(envp);

	if (pid < 0) {
		g_message("wmvpn: could not start %s: %s", gp_path,
			  g_strerror(errno));
		set_state(VPN_ERROR);
		return;
	}

	g_unix_set_fd_nonblocking(fd, TRUE, NULL);

	s = g_new0(Session, 1);
	s->kind = kind;
	s->pid = pid;
	s->fd = fd;
	s->partial = g_string_new(NULL);
	s->io_watch = g_unix_fd_add(fd, G_IO_IN | G_IO_HUP | G_IO_ERR,
				    on_output, s);
	s->child_watch = g_child_watch_add(pid, on_client_exit, s);
	session = s;

	if (poll_timer) {
		g_source_remove(poll_timer);
		poll_timer = 0;
	}

	if (kind == SESSION_CONNECT) {
		attempt_active = TRUE;
		attempt_auto_factor = FALSE;
		set_state(VPN_CONNECTING);
	} else {
		set_state(VPN_DISCONNECTING);
	}
}

/* --- public ------------------------------------------------------------- */

static gboolean gp_can_connect(void)
{
	if (session)
		return FALSE;

	switch (state) {
	case VPN_CONNECTED:
	case VPN_CONNECTING:
	case VPN_DISCONNECTING:
		return FALSE;
	default:
		return TRUE;
	}
}

static gboolean gp_can_stop(void)
{
	if (session)
		return session->kind == SESSION_CONNECT;

	/* VPN_CONNECTING without a session was started elsewhere. */
	return state == VPN_CONNECTED || state == VPN_CONNECTING;
}

static void gp_connect(void)
{
	if (gp_can_connect())
		session_start(SESSION_CONNECT);
}

static void gp_stop(void)
{
	if (!gp_can_stop())
		return;

	if (session)
		session_cancel(session);
	else
		session_start(SESSION_DISCONNECT);
}

static void gp_shutdown(void)
{
	if (session) {
		session_cancel(session);
		/* Nobody will be around to reap it otherwise. */
		if (!session->exited)
			kill(-session->pid, SIGKILL);
	}
	if (poll_proc)
		g_subprocess_force_exit(poll_proc);
	if (details_proc)
		g_subprocess_force_exit(details_proc);
}

static const char *gp_name(void)
{
	return config.portal ? config.portal : "GlobalProtect";
}

static const char *gp_interface(void)
{
	return GP_INTERFACE;
}

static const VpnBackend backend = {
	gp_name, gp_state, gp_connected_since, gp_interface, gp_can_connect,
	gp_can_stop, gp_connect, gp_stop, gp_shutdown
};

const VpnBackend *wmvpn_gp_backend(const GpConfig *gp_config,
				   VpnChangedFunc changed_func)
{
	config = *gp_config;
	changed = changed_func;

	gp_path = g_find_program_in_path(config.gp);
	if (!gp_path)
		gp_path = g_strdup(config.gp);

	start_poll();

	return &backend;
}
