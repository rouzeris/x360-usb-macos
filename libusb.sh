#!/bin/sh
# SPDX-License-Identifier: GPL-2.0-or-later
set -eu
dest="$PWD/build/usb"
mkdir -p "$dest"
cd "$dest"
archive=libusb-1.0.30.tar.bz2
if [ ! -f "$archive" ]; then
  curl -fLSs --retry 2 -o "$archive.part" "https://github.com/libusb/libusb/releases/download/v1.0.30/$archive"
  mv "$archive.part" "$archive"
fi
echo "fea36f34f9156400209595e300840767ab1a385ede1dc7ee893015aea9c6dbaf  $archive" | shasum -a 256 -c -
if [ ! -f "$dest/lib/libusb-1.0.a" ]; then
  tar -xjf "$archive"
  cd libusb-1.0.30
  ac_cv_func_pipe2=no ./configure --disable-shared --enable-static --prefix="$dest" > ../configure.log
  make -j4 > ../make.log
  make install >> ../make.log
fi
