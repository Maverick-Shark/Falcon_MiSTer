// Videl holds all sync outputs and CE inactive in reset. Supply black
// 640x480 to the scaler so the OSD can load TOS even without boot.rom.
// The 25 MHz pixel enable is derived from the Falcon's 32 MHz clock.
module falcon_video (
    input clk, standby, ce, hs, vs, de,
    input [23:0] rgb,
    output pixel, hsync, vsync, active,
    output [23:0] color
);
    reg [4:0] phase = 0;
    reg [9:0] x = 0, y = 0;
    wire [5:0] next_phase = {1'b0,phase} + 6'd25;

    always @(posedge clk) begin
        phase <= next_phase[4:0];
        if (next_phase[5]) begin
            x <= (x == 799) ? 0 : x + 1'd1;
            if (x == 799) y <= (y == 524) ? 0 : y + 1'd1;
        end
    end

    assign pixel  = standby ? next_phase[5] : ce;
    assign hsync  = standby ? !(x >= 656 && x < 752) : hs;
    assign vsync  = standby ? !(y >= 490 && y < 492) : vs;
    assign active = standby ? (x < 640 && y < 480) : de;
    assign color  = standby ? 24'd0 : rgb;
endmodule
