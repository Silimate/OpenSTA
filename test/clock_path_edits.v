module top (clk, d, clk_o, q);
  input clk, d;
  output clk_o, q;
  wire c1, c2, c3, n;
  BUF_X1 b1 (.A(clk), .Z(c1));
  BUF_X1 b2 (.A(c1), .Z(c2));
  BUF_X1 b3 (.A(c2), .Z(c3));
  BUF_X1 b4 (.A(c3), .Z(clk_o));
  DFF_X1 r1 (.CK(c1), .D(d), .Q(n));
  DFF_X1 r2 (.CK(c3), .D(n), .Q(q));
endmodule
