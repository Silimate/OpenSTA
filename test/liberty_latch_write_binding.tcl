source stadb_helpers.tcl

# Measure the clock and arrival of paths that actually cross the requested pin.
proc report_writes {pin port} {
  set seen {}
  foreach path [find_timing_paths -through [get_pins $pin] -to [get_ports $port] \
                    -group_path_count 4 -endpoint_path_count 4] {
    set arrival [format %.1f [expr {[$path data_arrival_time] * 1e12}]]
    lappend seen "[get_property $path startpoint_clock]@$arrival"
  }
  if {[llength $seen]} {
    puts "$pin -> $port: [join [lsort -unique $seen] {, }]"
  } else {
    puts "$pin -> $port: no path"
  }
}

if {[info exists binding_libdb]} {
  read_lib_db $binding_libdb
  puts "libdb"
} else {
  read_liberty liberty_latch_write_binding.lib
  puts "Liberty"
}
read_verilog liberty_latch_write_binding.v
link_design top
# With both read selects low, changing the stored word cannot affect QB.
puts "D to QB roles: [lsort [lmap edge [get_timing_edges -from a/D -to a/QB] { $edge role }]]"
set split_roles {}
foreach edge [get_timing_edges -from m/D0 -to m/Q] {
  dict set split_roles [$edge cond] [$edge role]
}
puts "Separate-data D0 to Q: unguarded=[dict get $split_roles {}], selected=[dict get $split_roles !S]"
create_clock -name write -period 318.4 -waveform {0 159.2} [get_ports wclk]
create_clock -name word0 -period 318.4 -waveform {0 159.2} [get_ports c0]
create_clock -name word1 -period 318.4 -waveform {159.2 318.4} [get_ports c1]
set_clock_latency -source 10.6 [get_clocks write]
set_clock_latency -source 13.7 [get_clocks {word0 word1}]
set_input_delay 0 -clock write [get_ports d]
create_clock -name read -period 318.4
set_output_delay 0 -clock read [get_ports {qa qe}]

# The write arrives at 182 ps. Word 0 closes and word 1 opens at 172.9 ps.
set_case_analysis 1 [get_ports s0]
set_case_analysis 0 [get_ports s1]
report_writes a/D qa
report_writes e/D qe
set_case_analysis 0 [get_ports s0]
set_case_analysis 1 [get_ports s1]
report_writes a/D qa

# Changing the read select still exposes the stored bit while word 0 is closed.
unset_case_analysis [get_ports s0]
set_case_analysis 0 [get_ports s1]
set_input_delay 182 -clock read [get_ports s0]
report_writes a/S0 qa
report_writes e/S qe

# Open word 0 and select it, keeping the same data arrival.
create_clock -name word0 -period 318.4 -waveform {159.2 318.4} [get_ports c0]
create_clock -name word1 -period 318.4 -waveform {0 159.2} [get_ports c1]
set_clock_latency -source 13.7 [get_clocks {word0 word1}]
set_case_analysis 1 [get_ports s0]
set_case_analysis 0 [get_ports s1]
report_writes a/D qa
report_writes e/D qe

if {![info exists binding_libdb]} {
  set db [make_result_file "liberty_latch_write_binding.libdb"]
  write_lib_db [get_libs write_binding] $db
  puts [stadb_run "set binding_libdb [list $db]\nsource liberty_latch_write_binding.tcl" warm]
}
