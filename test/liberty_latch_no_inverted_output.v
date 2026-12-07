module top (d, en, q);
  input d, en;
  output q;
  LATCH_Q u1 (.D(d), .EN(en), .Q(q));
endmodule
