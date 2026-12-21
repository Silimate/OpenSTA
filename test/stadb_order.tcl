# Snapshots do not depend on the address order of the Sdc containers.
#
# Each constraint is set on several objects, so any container written in
# address order gives a different file from one process to the next.

source stadb_helpers.tcl

set stadb_file1 [make_result_file "stadb_order.1.stadb"]
set stadb_file2 [make_result_file "stadb_order.2.stadb"]
set stadb_file3 [make_result_file "stadb_order.3.stadb"]
set stadb_file4 [make_result_file "stadb_order.4.stadb"]

set stadb_build {read_liberty ../examples/nangate45_slow.lib.gz
read_verilog ../examples/example1.v
link_design top
create_clock -name clk_a -period 10 clk1
create_clock -name clk_b -period 11 clk2
create_clock -name clk_c -period 12 clk3
foreach clk {clk_a clk_b clk_c} {
  set_clock_gating_check -setup 0.031 [get_clocks $clk]
  set_max_time_borrow 0.15 [get_clocks $clk]
  set_min_pulse_width 0.11 [get_clocks $clk]
  foreach port {in1 in2} {
    set_input_delay -clock $clk -add_delay 1.5 [get_ports $port]
  }
  set_output_delay -clock $clk -add_delay 0.5 [get_ports out]
}
foreach reg {r1 r2 r3} {
  set_clock_uncertainty -setup 0.055 [get_pins $reg/CK]
  set_min_pulse_width 0.09 [get_pins $reg/CK]
  set_max_time_borrow 0.07 [get_pins $reg/Q]
  set_sense -type clock -positive -clocks clk_a [get_pins $reg/CK]
}
set_data_check -from r1/CK -to r2/D -setup 0.13
set_data_check -from r1/CK -to r3/D -setup 0.14
set_data_check -from r2/CK -to r1/D -setup 0.15
foreach inst {u1 u2 r1 r2 r3} {
  set_pvt $inst -process 1.1 -voltage 1.02 -temperature 80
  set_clock_gating_check -setup 0.042 [get_cells $inst]
  set_timing_derate -late -cell_delay 1.08 [get_cells $inst]
  set_min_pulse_width 0.08 [get_cells $inst]
  set_max_time_borrow 0.06 [get_cells $inst]
}
foreach pin {u1/A u2/A1 u2/A2} {
  set_clock_gating_check -setup 0.053 [get_pins $pin]
  set_max_capacitance 0.011 [get_pins $pin]
}
foreach net {r1q r2q u1z u2z} {
  set_voltage -object_list [get_nets $net] 0.99
  set_resistance 12.3 [get_nets $net]
  set_timing_derate -early -net_delay 0.95 [get_nets $net]
}
foreach port {in1 in2 clk1 clk2 clk3} {
  set_drive 4.5 [get_ports $port]
  set_max_transition 0.32 [get_ports $port]
  set_max_fanout 4 [get_ports $port]
  set_min_capacitance 0.001 [get_ports $port]
}
set_logic_zero in1
set_logic_one in2
set_case_analysis 0 [get_pins u2/A1]
set_case_analysis 1 [get_pins u1/A]
foreach cell {BUF_X1 BUF_X2 BUF_X4} {
  set_disable_timing [get_lib_pins */$cell/A]
  set_disable_timing -from A [get_lib_cells */$cell]
  set_disable_timing -to Z [get_lib_cells */$cell]
  set_disable_clock_gating_check [get_lib_cells */$cell]
  set_timing_derate -late -cell_delay 1.02 [get_lib_cells */$cell]
}
set_disable_timing -from A1 u2
set_disable_timing -from A2 u2
set_disable_timing -from A u1
set_disable_timing -from CK r1}

set out [stadb_run "$stadb_build\nwrite_sta_db $stadb_file1" order_1]
append out [stadb_run "$stadb_build\nwrite_sta_db $stadb_file2" order_2]
append out [stadb_run "read_sta_db $stadb_file1
write_sta_db $stadb_file3" order_3]
append out [stadb_run "read_sta_db $stadb_file3
write_sta_db $stadb_file4" order_4]
puts -nonewline $out
puts "same constraints same bytes: [expr {
  [stadb_contents $stadb_file1] eq [stadb_contents $stadb_file2] }]"
puts "restored same bytes: [expr {
  [stadb_contents $stadb_file3] eq [stadb_contents $stadb_file4] }]"

# Search tags name input delays by position, which has to survive a removed
# delay leaving a gap in the numbering.
set delay_build {read_liberty ../examples/nangate45_slow.lib.gz
read_verilog ../examples/example1.v
link_design top
create_clock -name clk -period 10 {clk1 clk2 clk3}
create_clock -name vclk -period 7
set_input_delay -clock clk 1 in1
set_input_delay -clock clk 2 in2}
set delay_report {puts BEGIN_REPORT
foreach port {in1 in2} {
  report_checks -from [get_ports $port] -format full -digits 4
}}
set timing "sta::find_timing -full_update"

proc delay_reports { log } {
  return [lindex [regexp -inline {BEGIN_REPORT(.*)} $log] 1]
}

set delay_file [make_result_file "stadb_order.delay.stadb"]
foreach {name edit} [list \
  "removed before timing" "unset_input_delay -clock clk in1\n$timing" \
  "removed after timing" "$timing\nunset_input_delay -clock clk in1\n$timing" \
  "removed without update" "$timing\nunset_input_delay -clock clk in1" \
  "replaced after timing" "$timing\nset_input_delay -clock vclk 0.3 in1\n$timing" \
  "replaced without update" "$timing\nset_input_delay -clock vclk 0.3 in1"] {
  file delete $delay_file
  set cold [delay_reports [stadb_run "$delay_build
$edit
write_sta_db $delay_file
$delay_report" order_cold]]
  set warm [delay_reports [stadb_run "read_sta_db $delay_file
$delay_report" order_warm]]
  puts "input delay $name has paths: [regexp {input external delay} $cold]"
  stadb_check "input delay $name" $cold $warm
}
