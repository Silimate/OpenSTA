module sub (a, z);
  input a;
  output z;

  BUF_X1 u (.A(a), .Z(z));
endmodule // sub

module top (in, out2, out3);
  input in;
  output out2, out3;
  wire n1;

  BUF_X1 u1 (.A(in), .Z(n1));
  sub s2 (.a(n1), .z(out2));
  sub s3 (.a(n1), .z(out3));
endmodule // top
