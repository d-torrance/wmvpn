AC_INIT([wmvpn], [0.1], [dtorrance9@gatech.edu])
AM_INIT_AUTOMAKE([foreign subdir-objects])
AC_CONFIG_SRCDIR([wmvpn.c])
AC_PROG_CC
PKG_CHECK_MODULES([x11], [x11 xext xpm])
PKG_CHECK_MODULES([dockapp], [dockapp])
PKG_CHECK_MODULES([glib], [glib-2.0 gio-2.0])
PKG_CHECK_MODULES([libnm], [libnm])

dnl The credentials dialog is the whole point of the helper, so unlike wmnm,
dnl WINGs is required rather than optional.
PKG_CHECK_MODULES([WINGS], [WINGs], [],
	[AC_MSG_ERROR([WINGs not found; install libwings-dev])])

dnl forkpty() moved into libc proper in glibc 2.34; older systems need -lutil.
AC_SEARCH_LIBS([forkpty], [util], [],
	[AC_MSG_ERROR([forkpty() not found])])

AC_CONFIG_FILES([Makefile])
AC_OUTPUT
