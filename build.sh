#!/bin/sh
# Builds filmray for this very computer. It needs a C++ compiler and Embree 4:
#   Ubuntu, Debian:  sudo apt install g++ libembree-dev
#   Fedora:          sudo dnf install gcc-c++ embree-devel
#   Mac:             xcode-select --install; brew install embree
#   Windows:         do it inside WSL (Ubuntu)
# For other computers than this one: CPU="-march=x86-64-v3" ./build.sh (any PC since about 2015)
cd "$(dirname "$0")" || exit 1
CXX=${CXX:-c++}
case "$(uname -m)" in arm64|aarch64) own="-mcpu=native" ;; *) own="-march=native" ;; esac
for d in /opt/homebrew /usr/local; do [ -d "$d/include/embree4" ] && where="-I$d/include -L$d/lib -Wl,-rpath,$d/lib"; done
$CXX -O3 ${CPU:-$own} -ffast-math -fwrapv -std=c++17 -Wall -Wextra -Wno-psabi -Wno-missing-field-initializers -Wno-unknown-warning-option -Wno-maybe-uninitialized \
  -isystem third_party -DFILMRAY_HOME="\"$PWD\"" $where $EXTRA src/main.cpp -o filmray -lembree4 -lpthread && echo "built $PWD/filmray"
