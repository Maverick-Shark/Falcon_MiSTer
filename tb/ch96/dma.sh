#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")/../.."
work=$(mktemp -d)
trap 'rm -rf -- "$work"' EXIT
iverilog -g2012 -s dma -o "$work/dma" tb/ch96/dma.sv rtl/falcon/falcon_memarb.sv
vvp "$work/dma"
