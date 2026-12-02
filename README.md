# wmvpn

VPN frontend as a Window Maker dockapp.

wmvpn shows whether a VPN is connected, how long it has been up and the
traffic through it, with buttons to connect and to disconnect or cancel a
connection in progress.

It drives either NetworkManager, which covers WireGuard and the VPNs its
plugins support (OpenVPN, and openconnect for AnyConnect, GlobalProtect and
others), or Palo Alto Networks' own `globalprotect` command line client.
With NetworkManager, wmvpn is its own secret agent and runs the VPN plugin's
login dialog, so it needs neither root nor a desktop applet.  With
`globalprotect`, it asks for credentials with a WINGs dialog,
`wmvpn-askpass`, and answers the second factor with `push` by default, so in
the usual case connecting is one click and a tap on your phone.

## Usage

    wmvpn [--backend nm|globalprotect] [--connection NAME] [--interface NAME]
          [--portal HOST] [--username USER] [--factor push|phone|ask]
          [--interval SECONDS] [--gp PATH]

Options are given on the command line; Window Maker's dock remembers them
(Settings → "Application path and arguments").  wmvpn never stores
passwords itself.

For NetworkManager VPNs that log in through a plugin, you also need the
plugin's GNOME package, such as `network-manager-openconnect-gnome` on
Debian and Ubuntu.  It provides the login dialog that wmvpn runs, and lets
`nm-connection-editor` create the connection in the first place.

## Building

You need libdockapp, WINGs, glib/gio, libnm and Xlib/Xpm development files:

    ./autogen.sh
    ./configure
    make

## License

GPL-2.0-or-later; see [COPYING](COPYING).
