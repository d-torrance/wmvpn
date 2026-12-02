AM_CPPFLAGS = -DWMVPN_ASKPASS_PATH='"$(bindir)/wmvpn-askpass"'

bin_PROGRAMS = wmvpn wmvpn-askpass

wmvpn_SOURCES = \
	wmvpn.c \
	wmvpn.h \
	wmvpn-loop.c \
	wmvpn-loop.h \
	wmvpn-ui.c \
	wmvpn-ui.h \
	wmvpn-gp.c \
	wmvpn-gp.h \
	wmvpn-backend.h \
	wmvpn-net.c \
	wmvpn-net.h \
	wmvpn-nm.c \
	wmvpn-nm.h \
	wmvpn-nm-agent.c \
	wmvpn-nm-agent.h \
	wmvpn-askpass-client.c \
	wmvpn-askpass-client.h

wmvpn_CFLAGS = $(x11_CFLAGS) $(dockapp_CFLAGS) $(glib_CFLAGS) $(libnm_CFLAGS)
wmvpn_LDADD = $(dockapp_LIBS) $(x11_LIBS) $(glib_LIBS) $(libnm_LIBS)

wmvpn_askpass_SOURCES = wmvpn-askpass.c
wmvpn_askpass_CFLAGS = $(WINGS_CFLAGS) $(x11_CFLAGS)
wmvpn_askpass_LDADD = $(WINGS_LIBS) $(x11_LIBS)

dist_man1_MANS = wmvpn.1 wmvpn-askpass.1

EXTRA_DIST = README.md autogen.sh
