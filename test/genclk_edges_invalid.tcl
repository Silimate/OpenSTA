source stadb_helpers.tcl

set report {read_verilog genclk_edges_invalid.v
link_design genclk_edges_invalid
create_clock -name clk -period 10 [get_ports CLK_IN]
report_clock_properties}

read_liberty genclk_edges_invalid.lib
set lib_db [make_result_file "genclk_edges_invalid.libdb"]
write_lib_db [get_libs *] $lib_db
eval $report
puts [stadb_run "read_lib_db $lib_db
$report" warm]
