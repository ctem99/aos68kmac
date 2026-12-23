// Minimig's denise.v and agnus_spritedma.v whole, the bitplanes from outside: the register bus carries the host's
// write or, in a slot the sprite DMA takes, the channel's word, as in agnus.v; pix = the eight planes' bits on
// denise.v's bpldata_out
module top(input clk, input clk7_en, input c1, input c3, input reset, input ecs, input aga, input strhor,
  input [8:0] ahpos, input [10:0] vpos, input vbl, input vblend, input spren,
  input [8:1] wr_reg, input [15:0] wr_dat, input [15:0] mem_q, input [47:0] mem48, input [7:0] pix,
  output [20:1] adr, output ack);
wire req; wire [8:1] rga_o; assign ack = req & spren;
wire [8:1] rga = ack ? rga_o : wr_reg;
wire [15:0] din = ack ? mem_q : wr_dat;
reg was; always @(posedge clk) if (clk7_en) was <= ack;                    // chip48 is taken in the middle of the pixel
wire [47:0] c48 = (clk7_en ? ack : was) ? mem48 : {3{wr_dat}};
agnus_spritedma a(.clk(clk), .clk7_en(clk7_en), .reset(reset), .aga(aga), .ecs(ecs), .reqdma(req), .ackdma(ack),
 .hpos(ahpos), .vpos(vpos), .vbl(vbl), .vblend(vblend), .reg_address_in(rga), .reg_address_out(rga_o), .data_in(din), .address_out(adr));
denise d(.clk(clk), .clk7_en(clk7_en), .c1(c1), .c3(c3), .cck(1'b0), .reset(reset), .strhor(strhor), .bitplane_dma(1'b0),
 .bitplane_fetch_phase(1'b0), .bitplane_fetch_phase_valid(1'b0), .bitplane_fetch_unit_start(1'b0), .reg_address_in(rga),
 .data_in(din), .chip48(c48), .data_out(), .blank(1'b0), .red(), .green(), .blue(), .a1k(1'b0), .ecs(ecs), .aga(aga), .hires(), .shres());
endmodule
module denise_bitplanes(input clk, input clk7_en, input reset, input c1, input c3, input aga, input [8:1] reg_address_in,
  input [15:0] data_in, input [47:0] chip48, input hires, input shres, input [8:0] hpos, input strhor, input bitplane_dma,
  input bitplane_fetch_phase, input bitplane_fetch_phase_valid, input bitplane_fetch_unit_start, input blank, input hdiw,
  input [3:0] planes, output [8:1] bpldata);
assign bpldata = top.pix;
endmodule
// the FPGA's RAM block: the colours are not looked at
module denise_colortable_ram_mf(input [3:0] byteena_a, input clock, input [31:0] data, input enable, input [7:0] rdaddress,
  input [7:0] wraddress, input wren, output [31:0] q);
assign q = 0;
endmodule
