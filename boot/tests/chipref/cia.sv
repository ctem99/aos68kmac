// Minimig's 8520: the two interval timers, the time of day clock and the interrupt control, on one register bus as in ciab.v
module top(input clk, input reset, input wr, input rd, input [3:0] rs, input [7:0] din, input eclk, input tick, output [7:0] dout, output irq);
wire [7:0] oi, oa, ob, od; wire ovf, ta, tb, al; wire e = wr | rd;
cia_int i(.clk(clk), .clk7_en(1'b1), .wr(wr), .reset(reset), .icrs(e && rs == 4'hD), .ta(ta), .tb(tb), .alrm(al), .flag(1'b0), .ser(1'b0), .data_in(din), .data_out(oi), .irq(irq));
cia_timera a(.clk(clk), .clk7_en(1'b1), .wr(wr), .reset(reset), .tlo(e && rs == 4'h4), .thi(e && rs == 4'h5), .tcr(e && rs == 4'hE), .data_in(din), .data_out(oa),
 .eclk(eclk), .cnt(1'b1), .tmra_ovf(ovf), .spmode(), .irq(ta));
cia_timerb b(.clk(clk), .clk7_en(1'b1), .wr(wr), .reset(reset), .tlo(e && rs == 4'h6), .thi(e && rs == 4'h7), .tcr(e && rs == 4'hF), .data_in(din), .data_out(ob),
 .eclk(eclk), .cnt(1'b1), .tmra_ovf(ovf), .irq(tb));
cia_timerd d(.clk(clk), .clk7_en(1'b1), .wr(wr), .reset(reset), .tlo(e && rs == 4'h8), .tme(e && rs == 4'h9), .thi(e && rs == 4'hA), .tcr(e && rs == 4'hF), .data_in(din), .data_out(od),
 .count(tick), .irq(al));
assign dout = oi | oa | ob | od;
endmodule
