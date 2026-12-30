# Output delays follow incremental changes to their reference pin's clock arrival.
read_liberty asap7_small.lib.gz
read_verilog reg1_asap7.v
link_design top
create_clock -name clk -period 500 {clk1 clk2 clk3}
set_propagated_clock [get_clocks clk]
set_input_transition 10 {in1 in2 clk1 clk2 clk3}
set_output_delay -clock clk 1 -reference_pin r1/CLK [get_ports out]

proc report_slacks { label } {
  puts $label
  puts "r3/Q [get_property [get_pins r3/Q] slack_max]"
  report_worst_slack -min
}

report_slacks "initial"
set_assigned_delay -net 80 -from [get_ports clk1] -to [get_pins r1/CLK]
report_slacks "later reference pin"
