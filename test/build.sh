#!/bin/sh
# SPDX-License-Identifier: Apache-2.0
# Build all of BabbleSim out of tree: test/build.sh <output path>
# It is "make everything", plus a way around compilers without -m32.
set -e
here=$(cd "$(dirname "$0")" && pwd)
export BSIM_OUT_PATH="${1:?Usage: $0 <output path>}"
mkdir -p "$BSIM_OUT_PATH"
if ! echo 'int main(void) {return 0;}' | gcc -m32 -x c -o /dev/null - 2>/dev/null; then
  echo "This gcc cannot build for 32 bits: building the 32 bit libraries for 64 bits instead"
  PATH="$here/no_m32:$PATH"
fi
cd "$here/../../.."
make -s everything
