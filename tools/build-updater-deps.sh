#!/bin/sh
# Build the same TLS stack used by other PS5 payloads, with pinned sources.
# PS5_PAYLOAD_SDK must be the v0.50 SDK root (or compatible).
set -eu
prefix=$1
export PATH="$PS5_PAYLOAD_SDK/bin:$PATH"
mkdir -p "$prefix"
prefix=$(cd "$prefix" && pwd)
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT HUP INT TERM
cd "$tmp"
fetch() {
  curl --fail --location --retry 3 --silent --show-error --proto '=https' --proto-redir '=https' "$1" -o "$2"
  printf '%s  %s\n' "$3" "$2" | sha256sum -c -
}
fetch "https://github.com/Mbed-TLS/mbedtls/releases/download/mbedtls-3.6.8/mbedtls-3.6.8.tar.bz2" mbedtls.tar.bz2 bc54b818e87f49c0b3281dd85d24adaede0e63b4e822e3fbd49c005a38b9595b
tar -xjf mbedtls.tar.bz2
cd mbedtls-3.6.8
make -j2 CC=prospero-clang AR=prospero-ar RANLIB=prospero-ranlib CFLAGS="-O2" lib
mkdir -p "$prefix/include" "$prefix/lib"
cp -R include/mbedtls include/psa "$prefix/include/"
cp library/libmbedtls.a library/libmbedx509.a library/libmbedcrypto.a "$prefix/lib/"
cd "$tmp"
fetch "https://github.com/curl/curl/releases/download/curl-8_23_0/curl-8.23.0.tar.xz" curl.tar.xz 8dadd7d2536a314f982ad05a651b713f426bf7d02cc2c76cffb9796f2218e6c5
tar -xJf curl.tar.xz
cd curl-8.23.0
CC=prospero-clang AR=prospero-ar RANLIB=prospero-ranlib \
  ./configure --host=x86_64-pc-freebsd --prefix="$prefix" \
    --with-mbedtls="$prefix" --without-openssl --without-libpsl \
    --disable-shared --enable-static --disable-docs --disable-manual \
    --disable-ftp --disable-ldap --disable-ldaps --disable-rtsp \
    --disable-proxy --disable-dict --disable-telnet --disable-tftp \
    --disable-pop3 --disable-imap --disable-smb --disable-smtp --disable-gopher \
    --disable-mqtt --without-zlib --without-brotli --without-zstd \
    --without-nghttp2 --without-libidn2 --without-libssh2
make -j2 -C lib
make -C lib install
make -C include install
test -s "$prefix/lib/libcurl.a"
test -f "$prefix/include/curl/curl.h"
touch "$prefix/.ready"
