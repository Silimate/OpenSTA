# Clock skew, generated clock latency and clock slew checks follow clock path edits.
read_liberty ../examples/nangate45_slow.lib.gz
read_verilog clock_path_edits.v
link_design top
create_clock -name clk -period 10 [get_ports clk]
create_generated_clock -name clk_o -divide_by 1 -source [get_ports clk] [get_ports clk_o]
set_propagated_clock [all_clocks]
set_input_transition 0.1 [all_inputs]
set_output_delay 0.2 -clock clk_o [get_ports q]

proc report_skew { label } {
  puts "$label"
  report_clock_skew -clock clk -hold -digits 3
}

proc report_edit { label } {
  report_skew $label
  puts "slack [format %.3f [get_property [find_timing_paths -to q] slack]]"
}

report_skew "initial"
set_input_transition 1.0 [get_ports clk]
report_skew "clock slew"
set_clock_latency -source 1 [get_clocks clk]
report_skew "source latency"
set_timing_derate -late 1.5
report_edit "derate"
replace_cell b2 BUF_X8
report_edit "resize b2"
disconnect_pin c1 b2/A
disconnect_pin c2 b2/Z
disconnect_pin c2 b3/A
connect_pin c1 b3/A
delete_instance b2
report_edit "remove b2"
report_checks -to q -format full_clock_expanded

set_max_transition -clock_path 0.05 [get_clocks clk]
report_check_types -max_slew -violators
