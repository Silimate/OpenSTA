# Output delays follow incremental changes to their reference pin's clock arrival.
read_liberty asap7_small.lib.gz
read_verilog reg1_asap7.v
link_design top
make_instance b1 BUFx2_ASAP7_75t_R
make_net b1z
connect_pin clk1 b1/A
connect_pin b1z b1/Y
create_clock -name clk -period 500 {clk1 clk2 clk3}
set_propagated_clock [get_clocks clk]
set_input_transition 10 {in1 in2 clk1 clk2 clk3}
set_output_delay -clock clk 1 -reference_pin b1/Y [get_ports out]

proc report_slacks { label } {
  puts $label
  puts "r3/Q [get_property [get_pins r3/Q] slack_max]"
  report_worst_slack -min
}

report_slacks "initial"
set_assigned_delay -net 80 -from [get_ports clk1] -to [get_pins b1/A]
report_slacks "later reference pin"
sta::move_pin_constraints_cmd [get_pins b1/Y] [get_pins r1/CLK]
report_slacks "moved reference pin"
set_assigned_delay -net 80 -from [get_ports clk1] -to [get_pins r1/CLK]
report_slacks "later moved reference pin"
disconnect_pin clk1 r1/CLK
report_slacks "reference pin without a clock"
