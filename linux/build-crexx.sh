#!/bin/sh
set -eu
export CC="${CC:-clang}" CXX="${CXX:-clang++}"
cmake -S "$1" -B "$2" -G Ninja -DCMAKE_BUILD_TYPE=Release \
    -DBUILD_TESTING=OFF -DENABLE_LLAMA=OFF -DCREXX_ENABLE_JIT=ON \
    -DLLVM_DIR="$(llvm-config --cmakedir)"
cmake --build "$2" --parallel 4 --target rxc rxas rxlink rxvm rxforge \
    rxstdlib_forge rxvml rxpashim cstream_static
