# wmvpn

GlobalProtect VPN frontend as a Window Maker dockapp.

wmvpn shows whether Palo Alto Networks' GlobalProtect VPN is connected, how
long it has been up and the traffic through it, with buttons to connect and
to disconnect or cancel a connection in progress.  It drives the official `globalprotect` command line client on a
pseudo-terminal, and asks for credentials with a WINGs dialog,
`wmvpn-askpass`.

The second factor is answered with `push` by default, so in the usual case
connecting is one click and a tap on your phone.  If a push or phone call
fails, or with `--factor ask`, the dialog lets you choose Push, Phone or a
passcode instead.

## Usage

    wmvpn [--portal HOST] [--username USER] [--factor push|phone|ask]
          [--interval SECONDS] [--gp PATH] [--interface NAME]

Options are given on the command line; Window Maker's dock remembers them
(Settings → "Application path and arguments").  Passwords are never stored.

## Building

You need libdockapp, WINGs, glib/gio and Xlib/Xpm development files:

    ./autogen.sh
    ./configure
    make

## License

GPL-2.0-or-later; see [COPYING](COPYING).
