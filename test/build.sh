#!/bin/sh
# Copyright (c) 2026-2027 Yago Fontoura do Rosario <yago.rosario@hotmail.com.br>
# SPDX-License-Identifier: Apache-2.0
# Build all of BabbleSim out of tree: test/build.sh <output path>
set -e
here=$(cd "$(dirname "$0")" && pwd)
export BSIM_OUT_PATH="${1:?Usage: $0 <output path>}"
mkdir -p "$BSIM_OUT_PATH"
cd "$here/../../.."
make -s everything
