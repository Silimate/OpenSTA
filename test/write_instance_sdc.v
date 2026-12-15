module instance_sdc_top (
  input clk,
  input clk2,
  input rst,
  input a,
  input b,
  output y,
  output z
);

  wire clk_div, q, valid, w;

  instance_sdc_div u_div (.clk(clk), .clk_div(clk_div));
  instance_sdc_src u_src (.clk(clk), .rst(rst), .a(a), .q(q), .valid(valid));
  AND2_X1 u_and (.A1(q), .A2(b), .ZN(w));
  instance_sdc_dst u_dst (.clk(clk_div), .clk2(clk2), .d(w), .en(valid), .sel(b), .y(y), .z(z));

endmodule

// clk_div is bidirectional and driven from inside
module instance_sdc_div (
  input clk,
  inout clk_div
);

  wire qn;

  DFF_X1 div_reg (.D(qn), .CK(clk), .Q(clk_div), .QN(qn));

endmodule

module instance_sdc_src (
  input clk,
  input rst,
  input a,
  output q,
  output valid
);

  wire d;

  AND2_X1 u_gate (.A1(a), .A2(rst), .ZN(d));
  DFF_X1 q_reg (.D(d), .CK(clk), .Q(q));
  DFF_X1 valid_reg (.D(q), .CK(clk), .Q(valid));

endmodule

module instance_sdc_dst (
  input clk,
  input clk2,
  input d,
  input en,
  input sel,
  output y,
  output z
);

  wire gated, r;

  AND2_X1 u_en (.A1(d), .A2(en), .ZN(gated));
  DFF_X1 r_reg (.D(gated), .CK(clk), .Q(r));
  instance_sdc_core u_core (.clk2(clk2), .r(r), .sel(sel), .y(y), .z(z));

endmodule

module instance_sdc_core (
  input clk2,
  input r,
  input sel,
  output y,
  output z
);

  wire m;

  AND2_X1 u_mix (.A1(r), .A2(sel), .ZN(m));
  DFF_X1 s_reg (.D(m), .CK(clk2), .Q(z));
  BUF_X1 u_buf (.A(m), .Z(y));

endmodule
