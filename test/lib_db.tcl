# Per-library .libdb cache. Liberty-only write/read, and write after STA
# structures are already loaded.

source stadb_helpers.tcl

set dump {foreach cell {BUF_X1 DFF_X1 AND2_X1} {
  stadb_dump_liberty_cell [get_lib_cells */$cell]
}
foreach_in_collection port [get_lib_pins */BUF_X1/*] {
  stadb_dump_liberty_port $port
}}

set lib_file [make_result_file "lib_db.nangate.libdb"]
stadb_run "read_liberty ../examples/nangate45_slow.lib.gz
write_lib_db \[get_libs *\] $lib_file" libdb_w
set cold_l [stadb_run "read_liberty ../examples/nangate45_slow.lib.gz
$dump" libdb_lc]
set warm_l [stadb_run "read_lib_db $lib_file
$dump" libdb_lr]
stadb_check "lib_db liberty only" $cold_l $warm_l

# Dump one library after the design is linked and timed.
set sta_file [make_result_file "lib_db.linked.libdb"]
set sta_build {read_liberty ../examples/nangate45_slow.lib.gz
read_verilog ../examples/example1.v
link_design top
create_clock -name clk -period 10 {clk1 clk2 clk3}}
stadb_run "$sta_build
sta::find_timing -full_update
write_lib_db \[get_libs *\] $sta_file" libdb_sw
set report {report_checks -digits 4 -path_delay min_max}
set cold_s [stadb_run "$sta_build
$report" libdb_sc]
set warm_s [stadb_run "read_lib_db $sta_file
read_verilog ../examples/example1.v
link_design top
create_clock -name clk -period 10 {clk1 clk2 clk3}
$report" libdb_sr]
stadb_check "lib_db sta after linked write" $cold_s $warm_s

# clock_gate_test_pin, through the activity of clock gates with a test enable.
set gate_reads {}
set gate_warm_reads {}
foreach lib {asap7_small asap7_seq} {
  set db_file [make_result_file "lib_db.$lib.libdb"]
  stadb_run "read_liberty $lib.lib.gz
write_lib_db \[get_libs *\] $db_file" libdb_gw_$lib
  append gate_reads "read_liberty $lib.lib.gz\n"
  append gate_warm_reads "read_lib_db $db_file\n"
}
set gate_dump {read_verilog power_clock_gate_test_enable.v
link_design power_clock_gate_test_enable
create_clock -name clk -period 100 [get_ports clk]
set_power_activity -input_ports {en te} -activity 0.1 -duty 0.5
set_case_analysis 0 [get_ports en]
puts "cg0 [get_property [get_pins cg0/GCLK] activity]"
puts "cg1 [get_property [get_pins cg1/GCLK] activity]"}
set cold_g [stadb_run "$gate_reads$gate_dump" libdb_gc]
set warm_g [stadb_run "$gate_warm_reads$gate_dump" libdb_gr]
stadb_check "lib_db clock gate test pin" $cold_g $warm_g

# Cell attributes written back to Liberty.
set ret_db [make_result_file "lib_db.retention.libdb"]
set cold_ret [make_result_file "lib_db.retention.cold.lib"]
set warm_ret [make_result_file "lib_db.retention.warm.lib"]
stadb_run "read_liberty liberty_retention_cell.lib
write_lib_db \[get_libs *\] $ret_db
sta::write_liberty test_retention_cell $cold_ret" libdb_rw
stadb_run "read_lib_db $ret_db
sta::write_liberty test_retention_cell $warm_ret" libdb_rr
stadb_check_files "lib_db cell attributes" $cold_ret $warm_ret
