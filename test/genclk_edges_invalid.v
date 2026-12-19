module genclk_edges_invalid (
  input wire CLK_IN,
  output wire OUT_TWO,
  output wire OUT_FOUR,
  output wire OUT_THREE
);

  GEN_TWO u_two (
    .CLK_IN(CLK_IN),
    .CLK_OUT(OUT_TWO)
  );

  GEN_FOUR u_four (
    .CLK_IN(CLK_IN),
    .CLK_OUT(OUT_FOUR)
  );

  GEN_THREE u_three (
    .CLK_IN(CLK_IN),
    .CLK_OUT(OUT_THREE)
  );

endmodule
