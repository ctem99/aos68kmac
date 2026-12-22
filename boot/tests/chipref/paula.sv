// Minimig's paula_audio.v whole with agnus_audiodma.v: the register bus carries the host's write or, in the audio slots
// of a line, the DMA's word, as in agnus.v (hpos[0] = cck, agnus_beamcounter.v; strhor = agnus.v's strhor_paula)
module top(input clk, input reset, input [8:0] hpos, input strhor, input [8:1] wr_reg, input [15:0] wr_dat, input [3:0] dmaen,
  input [3:0] pend, input [15:0] mem_q, output [20:1] adr, output ack, output [3:0] irq, output [14:0] l, output [14:0] r);
wire [3:0] dl, ds; wire [8:1] rga_o;
wire [8:1] rga = ack ? rga_o : wr_reg;
wire [15:0] din = ack ? mem_q : wr_dat;
agnus_audiodma a(.clk(clk), .clk7_en(1'b1), .dma(ack), .audio_dmal(dl), .audio_dmas(ds), .hpos(hpos), .reg_address_in(rga),
 .reg_address_out(rga_o), .data_in(din), .address_out(adr));
paula_audio p(.clk(clk), .clk7_en(1'b1), .cck(hpos[0]), .rst(reset), .strhor(strhor), .reg_address_in(rga), .data_in(din),
 .dmaena(dmaen), .audint(irq), .audpen(pend), .dmal(dl), .dmas(ds), .ldata(l), .rdata(r), .ldata_okk(), .rdata_okk());
endmodule
