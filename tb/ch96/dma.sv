// The arbiter operates in the original guest window. Its output is
// relocated in falcon_system, checked separately by the system bench.
module dma;
    bit clk,reset=1;
    bit [3:0] ram_mb=14;
    bit vid_req, ld_wr;
    wire vid_ack, vid_valid, ld_busy;
    wire [63:0] vid_data;
    bit [23:0] ld_addr=24'he7ffff;
    bit d0_req, d1_req, d1_we, d2_req, d2_we, d3_req, snoop_hold;
    bit [23:1] d0_addr, d2_addr;
    bit [28:1] d1_addr;
    wire d0_ack,d1_ack,d1_bad,d2_ack,d3_ack;
    wire [15:0] d1_rdata,d2_rdata;
    wire snoop_we,owr_we;
    wire [28:0] snoop_addr;
    wire [23:3] owr_addr;
    bit DDRAM_BUSY=1, DDRAM_DOUT_READY;
    bit [63:0] DDRAM_DOUT=64'hefcdab8967452301;
    wire [28:0] DDRAM_ADDR;
    wire [7:0] DDRAM_BURSTCNT,DDRAM_BE;
    wire DDRAM_WE,DDRAM_RD;
    wire [63:0] DDRAM_DIN;
    falcon_memarb #(.TT(0)) dut(
        .clk, .reset, .ram_mb, .tt_top(29'd0),
        .vid_req, .vid_addr(21'h1ffffc), .vid_ack, .vid_data, .vid_valid,
        .ld_wr, .ld_addr, .ld_data(8'h5a), .ld_busy,
        .d0_req,.d0_we(1'b1),.d0_addr,.d0_be(2'b11),.d0_wdata(16'haabb),.d0_ack,
        .d1_req,.d1_we,.d1_addr,.d1_be(2'b11),.d1_wdata(16'hcdef),.d1_ack,.d1_bad,.d1_rdata,
        .d2_req,.d2_we,.d2_addr,.d2_be(2'b10),.d2_wdata(16'hc000),.d2_ack,.d2_rdata,
        .d2_hold(1'b1),.d2_vme(1'b0),.d2_wide(1'b0),.d2_wdata64(64'd0),.d2_be8(8'd0),
        .d3_req,.d3_we(1'b1),.d3_addr(23'h75c000),.d3_be(2'b11),.d3_wdata(16'h4c50),.d3_ack,
        .cpu_req(1'b0), .cpu_we(1'b0), .cpu_burst(1'b0), .cpu_addr(27'd0),
        .cpu_be(4'd0),.cpu_wdata(32'd0),.snoop_hold,.snoop_we,.snoop_addr,.owr_we,.owr_addr,
        .DDRAM_BUSY,.DDRAM_DOUT_READY,.DDRAM_DOUT,.DDRAM_ADDR,.DDRAM_BURSTCNT,
        .DDRAM_RD,.DDRAM_WE,.DDRAM_BE,.DDRAM_DIN
    );
    always #5 clk=!clk;
    initial #10000 $fatal(1,"timeout");
    task tick; @(negedge clk); endtask
    task command(input bit wr,input [23:0] addr,input [7:0] mask,input [7:0] beats);
        while (!DDRAM_WE && !DDRAM_RD) tick;
        repeat (3) begin
            if (DDRAM_ADDR!=={8'h30,addr[23:3]} || DDRAM_BURSTCNT!==beats ||
                DDRAM_BE!==mask || DDRAM_RD!==!wr || DDRAM_WE!==wr)
                $fatal(1,"command mismatch %h, BE %h",DDRAM_ADDR,DDRAM_BE);
            tick;
        end
        DDRAM_BUSY=0; tick; DDRAM_BUSY=1;
        if (DDRAM_WE || DDRAM_RD) $fatal(1,"command repeated");
    endtask
    task reply;
        tick; DDRAM_DOUT_READY=1; tick; DDRAM_DOUT_READY=0;
    endtask
    task reject_disk(input [23:0] a,input bit wr);
        d1_addr=a>>1; d1_req=1; d1_we=wr;
        while (!d1_ack) begin
            tick;
            if(DDRAM_RD || DDRAM_WE || snoop_we) $fatal(1,"forbidden DMA at %h",a);
        end
        if(!d1_bad || d1_rdata!==0) $fatal(1,"bad DMA status");
        d1_req=0; tick;
    endtask
    initial begin
        repeat (3) tick;
        reset=0;
        ld_wr=1; tick; ld_wr=0;
        vid_req=1; d0_req=1; d0_addr=24'hdffffe>>1;
        d1_req=1; d1_we=1; d1_addr=0; d3_req=1;
        tick;
        if (!vid_ack || !ld_busy) $fatal(1,"video priority");
        vid_req=0;
        command(0,24'hffffe0,8'hff,4);
        repeat (4) begin
            reply;
            if (!vid_valid || vid_data!==64'h0123456789abcdef) $fatal(1,"Videl data");
        end
        tick;
        if (ld_busy || !owr_we || owr_addr!==ld_addr[23:3] || snoop_we) $fatal(1,"loader");
        command(1,ld_addr,8'h80,1);
        snoop_hold=1; repeat(4) tick;
        if (DDRAM_WE || snoop_we) $fatal(1,"snoop hold");
        snoop_hold=0; tick;
        if(!snoop_we || snoop_addr!==29'hdffffe || DDRAM_DIN[63:48]!==16'hbbaa)
            $fatal(1,"audio lanes");
        command(1,24'hdffffe,8'hc0,1);
        if (!d0_ack) $fatal(1,"audio ack");
        d0_req=0;
        command(1,0,8'h03,1);
        if (!d1_ack || d1_bad) $fatal(1,"disk vectors");
        d1_req=0;
        command(1,24'heb8000,8'h03,1);
        if (!d3_ack) $fatal(1,"printer ack");
        d3_req=0; tick;
        reject_disk(24'he00000,1);
        reject_disk(24'hfa0000,1);
        reject_disk(24'hffffff,0);
        ram_mb=4;
        reject_disk(24'h400000,1);
        reject_disk(24'h400000,0);
        // The blitter reads its own buffered write through the guest tag.
        d2_req=1; d2_addr=24'h3ffffc>>1;
        command(0,24'h3ffffc,8'hff,1); reply;
        if(!d2_ack || d2_rdata!==16'h89ab) $fatal(1,"blitter read");
        d2_req=0; tick; d2_req=1; d2_we=1; tick;
        if(!d2_ack) $fatal(1,"posted blit");
        d2_req=0;
        command(1,24'h3ffffc,8'h10,1);
        d2_req=1; d2_we=0; tick;
        if(!d2_ack || d2_rdata!==16'hc0ab || DDRAM_RD) $fatal(1,"blitter buffer");
        $display("PASS Videl arbitration, loader, DMA bounds, byte lanes, snoop stalls and blitter tags");
        $finish;
    end
endmodule
