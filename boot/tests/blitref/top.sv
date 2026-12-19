// Minimig's blitter alone, every bus slot free, a chip RAM behind it: the register bus carries the host's
// write, or in a slot the blitter takes the channel's data as Agnus does (reg_address_out, data_in)
module top(input clk, input reset, input [8:1] wr_reg, input [15:0] wr_dat, input [15:0] mem_q,
  output [20:1] adr, output we, output [15:0] dout, output ack, output busy, output active, output zero);
wire req; wire [8:1] rga_o; assign ack = req;
wire [8:1] rga = ack ? rga_o : wr_reg;
wire [15:0] din = ack ? mem_q : wr_dat;
agnus_blitter b(.clk(clk), .clk7_en(1'b1), .reset(reset), .ecs(1'b1), .clkena(1'b1), .enadma(1'b1), .reqdma(req),
 .ackdma(ack), .we(we), .zero(zero), .busy(busy), .int3(), .active(active), .flush(), .data_in(din), .data_out(dout),
 .reg_address_in(rga), .address_out(adr), .reg_address_out(rga_o));
endmodule
