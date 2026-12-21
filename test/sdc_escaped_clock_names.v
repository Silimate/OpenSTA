// u_blk/ff is one instance name with an escaped divider, not a hierarchy.
module sdc_escaped_clock_names (clk, clk2, d, q);
  input clk;
  input clk2;
  input d;
  output q;
  wire n1;

  DFFCLK r1 (.CLK(clk), .D(d), .Q(n1));
  DFFCLK \u_blk/ff  (.CLK(clk2), .D(n1), .Q(q));
endmodule
