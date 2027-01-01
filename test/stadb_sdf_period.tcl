# SDF PERIOD annotation of a Liberty pin min_period in a session file.
source stadb_helpers.tcl

set stadb_file [make_result_file "stadb_sdf_period.stadb"]
set build {read_liberty gf180mcu_sram.lib.gz
read_verilog stadb_sdf_period.v
link_design top
create_clock -name clk -period 21.5 [get_ports clk]}
set annotate {read_sdf stadb_sdf_period.sdf}
set dump {report_check_types -min_period -digits 4}

puts [stadb_run "$build
$dump" liberty]
stadb_run "$build
$annotate
sta::find_timing -full_update
write_sta_db $stadb_file" write
set cold [stadb_run "$build
$annotate
$dump" cold]
set warm [stadb_run "read_sta_db $stadb_file
$dump" warm]
puts $cold
stadb_check "sdf period" $cold $warm
