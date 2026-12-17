create_clock -name clk -period 10 [get_ports clk]
create_clock -name clk2 -period 7 [get_ports clk2]
create_clock -name clk2_slow -period 14 -add [get_ports clk2]
create_clock -name vclk -period 10
create_generated_clock -name clk_div -source [get_ports clk] -divide_by 2 \
  [get_pins u_div/div_reg/Q]
set_clock_groups -asynchronous -name async -group {clk clk_div vclk} \
  -group {clk2 clk2_slow}
set_input_delay -clock vclk 1 [get_ports {a b rst}]
set_output_delay -clock clk2 2 [get_ports {y z}]
