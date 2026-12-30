module top (clk, d, q);
  input clk, d;
  output q;
  wire c, c1, c2, c3, q1, q2, q3, n1, n2;
  BUF_X1 b (.A(clk), .Z(c));
  BUF_X1 b1 (.A(c), .Z(c1));
  BUF_X1 b2 (.A(c), .Z(c2));
  BUF_X1 b3 (.A(c), .Z(c3));
  DFF_X1 r1 (.CK(c1), .D(d), .Q(q1));
  DFF_X1 r2 (.CK(c2), .D(d), .Q(q2));
  DFF_X1 r3 (.CK(c3), .D(d), .Q(q3));
  AND2_X1 u1 (.A1(q1), .A2(q2), .ZN(n1));
  AND2_X1 u2 (.A1(n1), .A2(q3), .ZN(n2));
  DFF_X1 r4 (.CK(c1), .D(n2), .Q(q));
endmodule
