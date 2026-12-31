#!/bin/sh
# Build the native bridge and standalone compiler dependencies from one checkout.
set -eu
src=$1
sdk=$2
revision=$(git -C "$src" rev-parse HEAD)
if [ "$revision" != "$(tr -d '\r\n' < crexx/revision.txt)" ]; then
    echo "Expected cREXX revision $(cat crexx/revision.txt), found $revision" >&2
    exit 1
fi
cmake -S "$src" -B "$sdk" -G Ninja -DCMAKE_BUILD_TYPE=Release \
    -DBUILD_TESTING=OFF -DENABLE_LLAMA=OFF -DCREXX_ENABLE_JIT=ON \
    -DCREXX_BUILD_RESEARCH_COMPILERS=OFF -DENABLE_PARSER_MODE=OFF \
    -DCREXX_BUILD_COMMIT="$revision" -DLLVM_DIR="$LLVM_DIR"
cmake --build "$sdk" --parallel "${JOBS:-3}" --target \
    rxc rxas rxlink rxvm rxforge rxstdlib_forge rxvml rxpashim cstream_static \
    library classlib classlib_native fs_provider_package
cp "$src/LICENSE" "$sdk/LICENSE"
