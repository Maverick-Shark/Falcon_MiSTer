// Exercise the complete emu including HPS transfers. Replace only the
// vendor PLL and off-chip DDR, with variable latency and backpressure.
module pll(input refclk, rst, output outclk_0, outclk_1, locked);
    assign outclk_0 = refclk;
    assign outclk_1 = 0;
    assign locked = !rst;
endmodule

module boot (
    input clk, reset, fp, uio, strobe,
    input [15:0] word,
    input [23:0] inspect,
    output [7:0] data,
    output [15:0] reply,
    output [31:0] pc,
    output waiting, pixel, hs, vs, de, running, halted,
    output [23:0] rgb,
    output [3:0] ram_mb,
    output reg [31:0] reads=0, writes=0, bursts=0
);
    wire [45:0] hb;
    assign hb[35:33]={fp,uio,strobe};
    assign hb[31:16]=word;
    assign waiting=hb[37];
    assign reply=hb[15:0];
    reg [63:0] mem[2097152];
    reg [31:0] cycle=0;
    wire busy=cycle[3:0]>=13;
    reg [20:0] pos;
    reg [2:0] left=0, delay_count=0;
    wire valid=left!=0 && !delay_count;
    emu dut(.CLK_50M(clk),.CLK_AUDIO(clk),.RESET(reset),.HPS_BUS(hb),
            .UART_RXD(1'b1),.USER_IN('1),.DDRAM_BUSY(busy),.DDRAM_DOUT(mem[pos]),
            .DDRAM_DOUT_READY(valid),.VGA_R(rgb[23:16]),.VGA_G(rgb[15:8]),.VGA_B(rgb[7:0]),
            .CE_PIXEL(pixel),.VGA_HS(hs),.VGA_VS(vs),.VGA_DE(de));
    assign data=mem[inspect[23:3]][inspect[2:0]*8+:8];
    assign running=!dut.reset;
    assign halted=dut.system.cpu_halted;
    assign pc=dut.system.dbg_pc;
    assign ram_mb=dut.system.ram_mb;
    wire [31:0] phys={dut.DDRAM_ADDR,3'd0};
    wire [31:0] guest=phys-32'h1ee00000;
    wire [7:0] count=dut.DDRAM_BURSTCNT;
    always @(posedge clk) begin
        cycle<=cycle+1;
        if(delay_count) delay_count<=delay_count-1;
        if(valid) begin left<=left-1; pos<=pos+1; end
        if(!dut.PSRAM_CE_N || !dut.PSRAM2_CE_N || dut.PSRAM_SIO_OE || dut.PSRAM2_SIO_OE)
            $fatal(1,"PSRAM pads active");
        if(!busy && (dut.DDRAM_WE || dut.DDRAM_RD)) begin
            if(phys<32'h1ee00000 || phys>=32'h1fe00000 ||
               phys+count*8>32'h1fe00000 || left || dut.DDRAM_WE==dut.DDRAM_RD ||
               (count!=1 && (count!=4 || phys[4:0]!=0 || dut.DDRAM_WE)))
                $fatal(1,"DDR range/overlap %h burst %d",phys,count);
            if (dut.system.ma_addr!={8'h30,guest[23:3]}) $fatal(1,"incorrect relocation");
            if(dut.DDRAM_RD) begin
                pos<=guest[23:3]; left<=count; delay_count<=2+cycle[1:0];
                reads<=reads+1;
                if(count==4) bursts<=bursts+1;
            end else begin
                writes<=writes+1;
                for(integer i=0;i<8;i=i+1)
                    if(dut.DDRAM_BE[i]) mem[guest[23:3]][i*8+:8]<=dut.DDRAM_DIN[i*8+:8];
            end
        end
    end
endmodule
