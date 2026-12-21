# Clock names hold plain slashes and brackets, but the SDC writer escapes
# them where the clocks are referenced.
create_clock -name u_blk/clk_g -period 10 [get_ports clk]
create_clock -name {gen_clk[0]} -period 8 [get_ports clk2]
# Same name as the instance u_blk\/ff without its escape.
create_clock -name u_blk/ff -period 6

set_clock_uncertainty 0.25 [get_clocks {u_blk\/clk_g}]
set_clock_latency 1.5 [get_clocks {gen_clk\[0\]}]
set_input_delay 2 -clock {u_blk\/clk_g} [get_ports d]
set_clock_groups -asynchronous -group [get_clocks {u_blk\/clk_g}] \
  -group [get_clocks {gen_clk\[0\]}]
# -to is the instance: its exact name wins over the clock u_blk/ff.
set_false_path -from {u_blk\/clk_g} -to {u_blk\/ff}
