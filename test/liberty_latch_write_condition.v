module top(input cp0, cp1, d, s0, s1, x, y, launch,
           output q_table_01, q_table_10, q_latch_01, q_latch_10, q_default, q_mux,
           output q_ckmux, q_ckbuf);
  TABLE_01 table_01 (.CP0(cp0), .CP1(cp1), .D(d), .S0(s0), .S1(s1), .Q(q_table_01));
  TABLE_10 table_10 (.CP0(cp0), .CP1(cp1), .D(d), .S0(s0), .S1(s1), .Q(q_table_10));
  LATCH_01 latch_01 (.CP0(cp0), .CP1(cp1), .D(d), .S0(s0), .S1(s1), .Q(q_latch_01));
  LATCH_10 latch_10 (.CP0(cp0), .CP1(cp1), .D(d), .S0(s0), .S1(s1), .Q(q_latch_10));
  TABLE_DEFAULT default_arc (.CP0(cp0), .CP1(cp1), .D(d), .S0(s0), .S1(s1), .Q(q_default));
  wire mux_data;
  MUX3 select3 (.A(d), .B(d), .C(d), .X(x), .Y(y), .Z(mux_data));
  TABLE_01 mux_latch (.CP0(cp0), .CP1(cp1), .D(mux_data), .S0(s0), .S1(s1), .Q(q_mux));
  wire mclk, bclk, mq, bq;
  MUX3 ckmux (.A(launch), .B(launch), .C(launch), .X(x), .Y(y), .Z(mclk));
  CLOCK_BUFFER ckbuf (.A(launch), .Z(bclk));
  LAUNCH mf (.CK(mclk), .D(d), .Q(mq));
  LAUNCH bf (.CK(bclk), .D(d), .Q(bq));
  TABLE_01 ckmux_latch (.CP0(cp0), .CP1(cp1), .D(mq), .S0(s0), .S1(s1), .Q(q_ckmux));
  TABLE_01 ckbuf_latch (.CP0(cp0), .CP1(cp1), .D(bq), .S0(s0), .S1(s1), .Q(q_ckbuf));
endmodule
