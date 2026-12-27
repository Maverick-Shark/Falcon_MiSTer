#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")/../.."
work=${1:-$(mktemp -d)}
mkdir -p "$work"
work=$(cd "$work" && pwd)
if [ "$#" = 0 ]; then trap 'rm -rf -- "$work"' EXIT; fi
# PS2DIV=0. Verilator needs the unused PS/2 signals declared in module scope.
sed '/wire        io_strobe=/i\
reg kbd_we, kbd_rd, mouse_we, mouse_rd;\
reg [7:0] kbd_data, mouse_data;\
wire [8:0] kbd_data_host, mouse_data_host;' template/sys/hps_io.sv > "$work/hps_io.sv"
printf '`define BUILD_DATE "000000"\n' > "$work/build_id.v"
mapfile -t rtl < <(awk '$3=="VERILOG_FILE" || $3=="SYSTEMVERILOG_FILE" {print $4}' files_030.qip files.qip files_ch96.qip)
verilator --cc --exe --build -j 2 -O2 --output-split 60000 --output-split-cfuncs 20000 \
    --top-module boot --Mdir "$work/obj" -Wno-fatal -Wno-BLKANDNBLK \
    -Wno-PINMISSING -Wno-WIDTH -Wno-TIMESCALEMOD -Wno-MULTIDRIVEN -Wno-UNOPTFLAT \
    -I"$work" -I"$PWD" -Irtl/AP68030/rtl -Irtl/AP68030/rtl/core -Irtl/falcon -Irtl/falcon/dsp \
    -DFALCON_NO_FPU -DMISTER_CHAMELEON96 -DMISTER_SMALL_VBUF \
    tb/ch96/boot.sv "$work/hps_io.sv" "${rtl[@]}" "$PWD/tb/ch96/boot.cpp"
"$work/obj/Vboot"
