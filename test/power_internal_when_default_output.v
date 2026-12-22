module top (clk, a, b, en);
  input clk, a, b, en;
  wire z1, z2, z3, q, q1, q2, q3;
  AND_WHEN_DEFAULT u_and (.A1(a), .A2(b), .Z(z1));
  XOR_WHEN_DEFAULT u_xor (.A(a), .B(b), .Z(z2));
  DFF_WHEN_DEFAULT u_dff (.D(a), .EN(en), .CK(clk), .Q(q));
  XOR_EDGE_DEFAULT u_edge (.A(a), .B(b), .Z(z3));
  DFF_DEFAULT u_default (.D(a), .EN(1'b0), .CK(clk), .Q(q1));
  DFF_NEVER_WHEN u_never (.D(a), .EN(1'b0), .CK(clk), .Q(q2));
  DFF_SPLIT_WHEN u_split (.D(a), .EN(en), .CK(clk), .Q(q3));
endmodule
