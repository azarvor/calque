#!/bin/sh
# Linux, macOS and FreeBSD use the same native build and checks.
set -eu
make_cmd=$1

if [ -d src/tests ]; then
    "$make_cmd" -j3 NDEBUG=1 all suite example
    "$make_cmd" NDEBUG=1 check profiles reference exercise
else
    echo "::notice::No src/tests in this checkout. Checking the API, CLI and SVG export."
    "$make_cmd" -j3 NDEBUG=1 all example check-api check-cli
    ./build/calque --demo --size 160x0 --replace build/ci-demo.svg
    grep -q '<path ' build/ci-demo.svg
fi
