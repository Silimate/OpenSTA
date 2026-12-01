module top(input wclk, c0, c1, d, s0, s1, output qa, qe, qs, q0, q1, qt0, qt1, qbypass, y);
  wire buffered;
  WRITE_LOW writer (.CP(wclk), .D(d), .Q(buffered));
  ARRAY a (.CP0(c0), .CP1(c1), .S0(s0), .S1(s1), .D(buffered), .QB(qa));
  EXPLICIT e (.CP(c0), .S(s0), .D(buffered), .QB(qe));
  SPLIT_DATA m (.CP(c0), .S(s0), .D0(buffered), .D1(d), .Q(qs));
  SHARED_WRITE r (.CP0(c0), .CP1(c1), .S0(s0), .S1(s1), .D(buffered), .Y(y));
  TWO_WORDS b (.CP0(c0), .CP1(c1), .S0(s0), .S1(s1), .D0(buffered), .D1(buffered),
               .Q0(q0), .Q1(q1), .BYPASS(qbypass));
  TWO_WORDS t (.CP0(c0), .CP1(c0), .S0(s0), .S1(s1), .D0(buffered), .D1(buffered),
               .Q0(qt0), .Q1(qt1));
endmodule
