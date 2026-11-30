module top(input clk, d, s, output q);
  wire w;
  AND3_X1 u (.A1(d), .A2(d), .A3(d), .ZN(w));
  GATED_LATCH latch (.CP(clk), .D(w), .S(s), .Q(q));
endmodule
