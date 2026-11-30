module top(input d, cp, s, output q0, q1);
  LATCH_PAIR u (.D(d), .CP(cp), .S(s), .Q0(q0), .Q1(q1));
endmodule
