#!/bin/bash
# Copyright 2026 ETF2L Contributors, Dave
#
# Builds the static libraries the git extension links, Mbed TLS and libgit2,
# for one target architecture into <prefix>/{include,lib}, from the sources
# fetch.py unpacked into <sources>. On Linux with clang and make, position
# independent and with hidden visibility, since they end up inside a shared
# library loaded into srcds; on Windows (Git Bash) with MSVC through CMake's
# Visual Studio generator and the static C runtime, as SourceMod links, and
# libgit2's functions not marked for export from the extension's DLL.
# Needs CMake on the PATH, and clang and make on Linux.
#
# Usage: build-deps.sh <x86|x86_64> <sources> <prefix>
set -euo pipefail

if [ "$#" -ne 3 ]; then
  echo "usage: build-deps.sh <x86|x86_64> <sources> <prefix>" >&2
  exit 1
fi
arch="$1"
sources="$(cd "$2" && pwd)"

case "$(uname -s)" in
  MINGW*|MSYS*|CYGWIN*) platform=windows ;;
  *)                    platform=linux ;;
esac

case "${platform}-${arch}" in
  linux-x86)      march="-m32 -march=pentium4 -msse2 -mfpmath=sse" ;;
  linux-x86_64)   march="-m64" ;;
  windows-x86)    vsarch=Win32 ;;
  windows-x86_64) vsarch=x64 ;;
  *)              echo "unknown architecture: ${arch}" >&2; exit 1 ;;
esac
prefix="$(mkdir -p "$3" && cd "$3" && pwd)"
mkdir -p "${prefix}/include" "${prefix}/lib"

# libgit2's options on both systems: HTTPS through Mbed TLS only, with its
# bundled zlib, regex and HTTP parser inside the library; no SSH, no
# authentication helpers, no programs
libgit2_options=(
  -DBUILD_SHARED_LIBS=OFF -DBUILD_TESTS=OFF -DBUILD_CLI=OFF -DBUILD_EXAMPLES=OFF
  -DUSE_HTTPS=mbedTLS -DUSE_SSH=OFF -DUSE_NTLMCLIENT=OFF -DUSE_GSSAPI=OFF
  -DUSE_BUNDLED_ZLIB=ON -DREGEX_BACKEND=builtin -DUSE_HTTP_PARSER=builtin
  -DUSE_ICONV=OFF -DUSE_NSEC=ON -DUSE_THREADS=ON
)

if [ "${platform}" = windows ]; then
  # Native Windows paths for CMake, which is no MSYS program
  sources="$(cygpath -m "${sources}")"
  prefix="$(cygpath -m "${prefix}")"
  msvc=(-G "Visual Studio 17 2022" -A "${vsarch}" -DCMAKE_POLICY_DEFAULT_CMP0091=NEW
        -DCMAKE_MSVC_RUNTIME_LIBRARY=MultiThreaded)

  # Mbed TLS through its CMake build: the Makefile needs a Unix toolchain
  work="$(cygpath -m "$(mktemp -d)")"
  cmake -S "${sources}/mbedtls" -B "${work}" "${msvc[@]}" \
    -DCMAKE_INSTALL_PREFIX="${prefix}" \
    -DENABLE_PROGRAMS=OFF -DENABLE_TESTING=OFF -DMBEDTLS_FATAL_WARNINGS=OFF \
    -DUSE_SHARED_MBEDTLS_LIBRARY=OFF -DUSE_STATIC_MBEDTLS_LIBRARY=ON
  cmake --build "${work}" --config Release --parallel
  cmake --install "${work}" --config Release
  rm -rf "${work}"

  # libgit2 marks its functions dllexport even in a static library, so
  # git.ext.dll would export all of them: it is built from a copy without
  # that, and the installed header matches it. Its tests/ stays behind: the
  # build does not use it, and its fixtures hold symlinks Git Bash may not
  # be allowed to create
  libgit2="$(cygpath -m "$(mktemp -d)")"
  for entry in "${sources}/libgit2"/*; do
    [ "$(basename "${entry}")" = tests ] || cp -a "${entry}" "${libgit2}/"
  done
  header="${libgit2}/include/git2/common.h"
  exported='# define GIT_EXTERN(type) __declspec(dllexport) type __cdecl'
  if ! grep -qF "${exported}" "${header}"; then
    echo "libgit2's common.h no longer has the line: ${exported}" >&2
    exit 1
  fi
  sed -i 's/^# define GIT_EXTERN(type) __declspec(dllexport) type __cdecl$/# define GIT_EXTERN(type) extern type __cdecl/' \
    "${header}"

  work="$(cygpath -m "$(mktemp -d)")"
  cmake -S "${libgit2}" -B "${work}" "${msvc[@]}" \
    -DCMAKE_INSTALL_PREFIX="${prefix}" \
    -DCMAKE_INSTALL_LIBDIR=lib \
    -DMBEDTLS_ROOT_DIR="${prefix}" \
    -DSTATIC_CRT=ON \
    "${libgit2_options[@]}"
  cmake --build "${work}" --config Release --parallel
  cmake --install "${work}" --config Release
  rm -rf "${work}" "${libgit2}" "${prefix}/lib/pkgconfig" "${prefix}/lib/cmake" "${prefix}/cmake"
  exit 0
fi

cflags="${march} -O2 -fPIC -fvisibility=hidden -fno-omit-frame-pointer -D_FILE_OFFSET_BITS=64"
jobs="$(nproc)"

# Mbed TLS: the library directory's Makefile builds the three archives
work="$(mktemp -d)"
cp -a "${sources}/mbedtls/." "${work}/"
make -C "${work}/library" -j"${jobs}" CC=clang AR=ar CFLAGS="${cflags}" \
  libmbedcrypto.a libmbedx509.a libmbedtls.a
cp "${work}"/library/libmbed{crypto,x509,tls}.a "${prefix}/lib/"
cp -r "${work}/include/mbedtls" "${work}/include/psa" "${prefix}/include/"
rm -rf "${work}"

work="$(mktemp -d)"
cmake -S "${sources}/libgit2" -B "${work}" \
  -DCMAKE_BUILD_TYPE=Release \
  -DCMAKE_C_COMPILER=clang \
  -DCMAKE_C_FLAGS="${cflags}" \
  -DCMAKE_INSTALL_PREFIX="${prefix}" \
  -DCMAKE_INSTALL_LIBDIR=lib \
  -DCMAKE_FIND_ROOT_PATH="${prefix}" \
  -DMBEDTLS_ROOT_DIR="${prefix}" \
  "${libgit2_options[@]}"
cmake --build "${work}" -j"${jobs}"
cmake --install "${work}"
rm -rf "${work}" "${prefix}/lib/pkgconfig" "${prefix}/lib/cmake"
