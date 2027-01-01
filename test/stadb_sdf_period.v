module top (clk);
  input clk;
  gf180mcu_fd_ip_sram__sram128x8m8wm1 mem (.CLK(clk));
endmodule
