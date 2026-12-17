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
set_input_transition 0.1 [get_ports {clk a}]
set_input_transition -min 0.05 [get_ports a]
set_input_transition -fall 0.2 [get_ports b]
set_load 2 [get_ports z]

# rst reaches only u_src/rst, so u_src gets -from its port rst
set_false_path -from [get_ports rst]
# Through a hierarchical pin of an instance
set_false_path -through [get_pins u_dst/en] -to [get_cells u_dst/r_reg]
# Through a net outside u_dst that reaches it through a port
set_false_path -through [get_nets w] -to [get_cells u_dst/u_core/s_reg]
# Through an instance: in u_core's own SDC, through all of its ports
set_multicycle_path 2 -hold -through [get_cells u_dst/u_core] \
  -to [get_cells u_dst/u_core/s_reg]
# Through a leaf pin: written as the pin of the instance that stands for it
set_false_path -hold -through [get_pins u_dst/u_core/u_mix/A1]
# Only inside one instance
set_min_delay 0.1 -to [get_cells u_dst/u_core/s_reg]
