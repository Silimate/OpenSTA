module top(input wclk, c0, c1, d, d1, s0, s1, output qa, qi, qe, qs, q0, q1, qt0, qt1, y);
  wire buffered, buffered1;
  WRITE_LOW writer (.CP(wclk), .D(d), .Q(buffered));
  WRITE_LOW writer1 (.CP(wclk), .D(d1), .Q(buffered1));
  ARRAY a (.CP0(c0), .CP1(c1), .S0(s0), .S1(s1), .D(buffered), .QB(qa), .Y(y));
  INVERTED_WORDS i (.CP0(c0), .CP1(c1), .S0(s0), .S1(s1), .D(buffered), .QB(qi));
  EXPLICIT e (.CP(c0), .S(s0), .D(buffered), .QB(qe));
  SPLIT_DATA m (.CP(c0), .S(s0), .D0(buffered), .D1(d), .Q(qs));
  TWO_WORDS b (.CP0(c0), .CP1(c1), .S0(s0), .S1(s1), .D0(buffered), .D1(buffered1),
               .Q0(q0), .Q1(q1));
  TWO_WORDS t (.CP0(c0), .CP1(c0), .S0(s0), .S1(s1), .D0(buffered), .D1(buffered1),
               .Q0(qt0), .Q1(qt1));
endmodule
