# A latch group may name one output, leaving the sequential with no inverted output.
read_liberty liberty_latch_no_inverted_output.lib
read_verilog liberty_latch_no_inverted_output.v
link_design top
create_clock -name clk -period 1000 [get_ports en]
set_input_delay 0 -clock clk [get_ports d]
report_power -instances [get_cells u1]
sta::make_equiv_cells [get_libs latch_no_inv]
puts "find_equiv_cells LATCH_Q: [llength [sta::find_equiv_cells [get_lib_cell latch_no_inv/LATCH_Q]]]"
