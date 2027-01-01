# Changing an input delay on a hierarchical pin after timing is found
# updates the arrivals of its leaf loads, including for write_sta_db.
source stadb_helpers.tcl
read_liberty asap7_small.lib.gz
read_verilog port_delay_hier_pin.v
link_design top
create_clock -name clk -period 1000
set_input_delay -clock clk 100 [get_ports a]
set_output_delay -clock clk 200 [get_ports z1]

proc report_z1 { msg } {
  puts "$msg [get_property [find_timing_paths -to z1] slack]"
}

report_z1 "port"
set_input_delay -clock clk 300 [get_pins sub1/in]
report_z1 "set"
set_input_delay -clock clk 400 [get_pins sub1/in]
report_z1 "change"
sta::find_timing
unset_input_delay -clock clk [get_pins sub1/in]
puts "write [catch { write_sta_db [make_result_file input_delay_hier_pin_stadb.stadb] }]"
report_z1 "unset"
