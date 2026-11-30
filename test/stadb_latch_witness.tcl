source helpers.tcl
suppress_msg 1298
read_liberty liberty_statetable_latch.lib
read_liberty ../examples/nangate45_slow.lib.gz
read_verilog stadb_latch_witness.v
link_design top
create_clock -name clk -period 1000 -waveform {300 650} [get_ports clk]
create_clock -name ref -period 1000
set_case_analysis 1 [get_ports s]
set_input_delay 100 -clock ref [get_ports d]
set_output_delay 0 -clock ref [get_ports q]
foreach {pin delay} {A1 50 A2 350 A3 700} {
  set_assigned_delay -cell -from [get_pins u/$pin] -to [get_pins u/ZN] $delay
}

# The middle arm is the only one arriving inside the 300-650 ps write window.
proc report_writes {} {
  set writes {}
  foreach end [find_timing_paths -to [get_ports q] -group_path_count 12 -endpoint_path_count 12] {
    set pins [lmap p [[$end path] pins] {get_full_name $p}]
    if {"latch/D" in $pins} {
      lappend writes [list [format %.1f [expr {[$end data_arrival_time] * 1e12}]] $pins]
    }
  }
  return [lsort -unique $writes]
}

puts "Cold: [report_writes]"
set db [make_result_file stadb_latch_witness.stadb]
write_sta_db $db
read_sta_db $db
puts "Restored: [report_writes]"
set_assigned_delay -cell -from [get_pins u/A2] -to [get_pins u/ZN] 410
puts "Changed middle arm: [report_writes]"
