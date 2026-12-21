# Liberty generated_clock groups skipped for invalid edges stay absent,
# and the valid one survives, after a .libdb write and reload.
source stadb_helpers.tcl

read_liberty genclk_edges_invalid.lib
set lib_db [make_result_file "genclk_edges_invalid_libdb.libdb"]
write_lib_db [get_libs *] $lib_db
puts [stadb_run "read_lib_db $lib_db
read_verilog genclk_edges_invalid.v
link_design genclk_edges_invalid
create_clock -name clk -period 10 \[get_ports CLK_IN\]
report_clock_properties" warm]
