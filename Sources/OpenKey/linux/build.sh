#!/bin/bash
# Build the OpenKey IBus engine. Needs libibus-1.0-dev + libglib2.0-dev; set SYSROOT to a
# `dpkg -x` extraction of those .debs to build without root.
set -e
cd "$(dirname "$0")"
R=${SYSROOT:-}
if [ -n "$R" ]; then
  INC="-I$R/usr/include/ibus-1.0 -I$R/usr/include/glib-2.0 -I$R/usr/lib/x86_64-linux-gnu/glib-2.0/include"
  LIBS="-l:libibus-1.0.so.5 -l:libgio-2.0.so.0 -l:libgobject-2.0.so.0 -l:libglib-2.0.so.0"
else
  INC=$(pkg-config --cflags ibus-1.0); LIBS=$(pkg-config --libs ibus-1.0)
fi
g++ -std=c++17 -O2 -DLINUX $INC -o openkey-ibus openkey_ibus.cpp -lX11 -l:libXtst.so.6 ../engine/{Engine,Vietnamese,Macro,SmartSwitchKey,ConvertTool}.cpp $LIBS
