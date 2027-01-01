module top (in, out);
  input in;
  output out;
  INV_X4 u1 (.A(in), .ZN(out));
endmodule
