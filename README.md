# wmvpn

GlobalProtect VPN frontend as a Window Maker dockapp.

wmvpn shows whether Palo Alto Networks' GlobalProtect VPN is connected and
gives you one button to connect, disconnect, or cancel a connection in
progress.  It drives the official `globalprotect` command line client on a
pseudo-terminal, and asks for credentials with a WINGs dialog,
`wmvpn-askpass`.

The second factor is answered with `push` by default, so in the usual case
connecting is one click and a tap on your phone.  If a push or phone call
fails, or with `--factor ask`, the dialog lets you choose Push, Phone or a
passcode instead.

## Usage

    wmvpn [--portal HOST] [--username USER] [--factor push|phone|ask]
          [--interval SECONDS] [--gp PATH]

Options are given on the command line; Window Maker's dock remembers them
(Settings → "Application path and arguments").  Passwords are never stored.

## Building

You need libdockapp, WINGs, glib/gio and Xlib/Xpm development files:

    autoreconf -i
    ./configure
    make

### Without root

`../deps/setup.sh` downloads the Ubuntu development packages with
`apt-get download` and unpacks them into `../deps/root`.  The headers match
the libraries already installed on the system.  libdockapp is linked
statically, because its runtime library is not normally installed.  Then:

    PKG_CONFIG_PATH=$PWD/../deps/root/usr/lib/x86_64-linux-gnu/pkgconfig:$PWD/../deps/root/usr/share/pkgconfig \
        ./configure
