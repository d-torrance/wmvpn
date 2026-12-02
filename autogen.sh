#!/bin/sh
# Regenerate the build system.  May be run from any directory, e.g. an
# out-of-tree build directory: ../wmvpn/autogen.sh

set -e

srcdir=$(dirname "$0")
test -n "$srcdir" || srcdir=.

autoreconf --force --install --verbose "$srcdir"
