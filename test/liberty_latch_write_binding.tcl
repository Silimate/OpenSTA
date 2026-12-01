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

if {[info exists binding_stadb]} {
  read_sta_db $binding_stadb
  puts "stadb"
} else {
  if {[info exists binding_libdb]} {
    read_lib_db $binding_libdb
    puts "libdb"
  } else {
    read_liberty liberty_latch_write_binding.lib
    puts "Liberty"
  }
  read_verilog liberty_latch_write_binding.v
  link_design top
  if {![info exists binding_libdb]} {
    set snapshot [make_result_file "liberty_latch_write_binding.stadb"]
    write_sta_db $snapshot
  }
}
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
set_output_delay 0 -clock read [get_ports {qa qe q0 q1 qt0 qt1 qbypass y}]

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

# The write reaches both data pins at 182 ps. Word 0 is open, word 1 is closed.
proc check_paths {through output clocks} {
  set actual {}
  foreach path [find_timing_paths -through [get_pins $through] -to [get_ports $output] \
                    -group_path_count 32 -endpoint_path_count 32] {
    lappend actual [get_property $path startpoint_clock]
  }
  set actual [lsort -unique $actual]
  if {$actual ne $clocks} {
    error "$through -> $output: expected clocks {$clocks}, found {$actual}"
  }
}

foreach {s0 s1 expected} {1 0 word0  0 1 {}  1 1 word0  0 0 {}} {
  set_case_analysis $s0 [get_ports s0]
  set_case_analysis $s1 [get_ports s1]
  check_paths r/D y $expected
  check_paths b/D0 q0 $expected
  check_paths b/D1 q1 $expected
}
check_paths b/D0 qbypass write
set_case_analysis 0 [get_ports s0]
set_case_analysis 1 [get_ports s1]
create_clock -name word0 -period 318.4 -waveform {0 159.2} [get_ports c0]
create_clock -name word1 -period 318.4 -waveform {159.2 318.4} [get_ports c1]
set_clock_latency -source 13.7 [get_clocks {word0 word1}]
check_paths r/D y word1
check_paths b/D0 q0 word1
check_paths b/D1 q1 word1
check_paths b/CP1 q1 word1

# Tied enables with unconstrained selects must stop every closed write.
unset_case_analysis [get_ports {s0 s1}]
check_paths t/D0 qt0 {}
check_paths t/D1 qt1 {}
create_clock -name word0 -period 318.4 -waveform {159.2 318.4} [get_ports c0]
set_clock_latency -source 13.7 [get_clocks word0]
check_paths t/D0 qt0 word0
check_paths t/D1 qt1 word0

# Both clock paths are legal when both distinct words are open and selected.
set_case_analysis 1 [get_ports {s0 s1}]
check_paths b/D0 q0 {word0 word1}
check_paths b/D1 q1 {word0 word1}
unset_case_analysis [get_ports s0]
set_case_analysis 0 [get_ports s1]
check_paths b/S0 q0 read

# The slower CP0 & CP1 arc is unavailable with CP1 held low.
set_case_analysis 1 [get_ports s0]
set_case_analysis 0 [get_ports c1]
check_paths b/CP0 q0 word0
report_writes b/D1 q1
puts "shared latch phases passed"

# SDF uses the original IOPATH, including when annotating both latch clocks.
read_sdf liberty_latch_write_binding.sdf
set edges [get_timing_edges -from r/D -to r/Y]
if {[llength $edges] != 2} {error "expected two latch clock alternatives"}
set scene [lindex [get_scenes *] 0]
foreach edge $edges {
  set delays {}
  foreach arc [$edge timing_arcs] {
    if {![$edge delay_annotated $arc $scene max]} {error "missing SDF annotation"}
    lappend delays [format %.1f [expr {[$edge arc_delay $arc $scene max] * 1e12}]]
  }
  if {[lsort $delays] ne {57.0 71.0}} {error "unexpected SDF delays: $delays"}
}
set sdf [make_result_file "liberty_latch_write_binding.output.sdf"]
write_sdf -no_timestamp -no_version $sdf
if {[regexp -all {\(IOPATH D Y } [stadb_contents $sdf]] != 1} {
  error "expected one original D to Y IOPATH"
}
puts "shared latch SDF passed"

if {![info exists binding_libdb] && ![info exists binding_stadb]} {
  set db [make_result_file "liberty_latch_write_binding.libdb"]
  write_lib_db [get_libs write_binding] $db
  puts [stadb_run "set binding_libdb [list $db]\nsource liberty_latch_write_binding.tcl" warm]
  puts [stadb_run "set binding_stadb [list $snapshot]\nsource liberty_latch_write_binding.tcl" snapshot]
}
