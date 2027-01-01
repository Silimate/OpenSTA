module top (clk, d, q1, q2);
  input clk, d;
  output q1, q2;
  DFF_X1 r1 (.D(d), .CK(clk), .Q(q1));
  DFF_X1 r2 (.D(d), .CK(clk), .Q(q2));
endmodule
