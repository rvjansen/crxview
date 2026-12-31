#!/bin/sh
set -eu
export CC="${CC:-clang}" CXX="${CXX:-clang++}"
export LLVM_DIR="${LLVM_DIR:-$(llvm-config --cmakedir)}" JOBS="${JOBS:-4}"
exec sh .github/scripts/build-sdk.sh "$1" "$2"
