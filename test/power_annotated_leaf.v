module power_annotated_leaf (clk, en, te, cen, gwen, wen, a, d, q, q1, q2);
  input clk, en, te, cen, gwen;
  input [7:0] wen;
  input [6:0] a;
  input [7:0] d;
  output [7:0] q;
  output q1, q2;
  wire gclk;

  ICGx1_ASAP7_75t_R icg (.CLK(clk), .ENA(en), .SE(te), .GCLK(gclk));
  DFFHQx4_ASAP7_75t_R ff_gated (.CLK(gclk), .D(d[0]), .Q(q1));
  DFFHQx4_ASAP7_75t_R ff_free (.CLK(clk), .D(d[1]), .Q(q2));
  gf180mcu_fd_ip_sram__sram128x8m8wm1 sram (.CLK(clk), .CEN(cen), .GWEN(gwen),
    .WEN(wen), .A(a), .D(d), .Q(q));
endmodule
