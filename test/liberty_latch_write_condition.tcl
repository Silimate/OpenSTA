# A shared D pin can write either word. Give the both-open case a distinct delay.
source helpers.tcl

proc output_arc {pin type sense when delay} {
  set condition ""
  if {$when ne ""} { set condition [format {when : "%s";} $when] }
  return [format {timing () {
    related_pin : "%s"; timing_type : %s; timing_sense : %s; %s
    cell_rise (scalar) { values ("%s"); } cell_fall (scalar) { values ("%s"); }
    rise_transition (scalar) { values ("2"); } fall_transition (scalar) { values ("2"); }
  }} $pin $type $sense $condition $delay $delay]
}

set f [open liberty_latch_write_condition.lib.in]
set template [read $f]
close $f
set storage(table) {
  statetable ("CP0 D", "BIT") { table : "H L : - : L, H H : - : H, L - : - : N"; }
  pin (W0) { direction : internal; internal_node : BIT; input_map : "CP0 D"; }
  pin (W1) { direction : internal; internal_node : BIT; input_map : "CP1 D"; }
}
set storage(latch) {
  latch (W0, W0N) { enable : "CP0"; data_in : "D"; }
  latch (W1, W1N) { enable : "CP1"; data_in : "D"; }
}
set read_mux {"!((W0 S0)|(W1 S1))"}
set data_arcs ""
foreach {when delay} {
  CP0&!CP1&S0&!S1 19.8   CP0&!CP1&S0&S1 19.8   CP0&CP1&S0&!S1 19.8
  CP0&CP1&S0&S1 100      CP0&CP1&!S0&S1 19.8   !CP0&CP1&!S0&S1 19.8
  !CP0&CP1&S0&S1 19.8
} {
  append data_arcs [output_arc D combinational negative_unate $when $delay]
}

foreach {instance form first second} {
  table_01 table CP0 CP1   table_10 table CP1 CP0
  latch_01 latch CP0 CP1   latch_10 latch CP1 CP0
  table_default table CP0 CP1
} {
  set timing $data_arcs
  if {$instance eq "table_default"} {
    set timing [output_arc D combinational negative_unate "" 100]
    append timing [output_arc D combinational negative_unate "CP0&CP1&S0&S1" 180]
  }
  foreach pin [list $first $second] {
    foreach when {D !D} {
      append timing [output_arc $pin rising_edge non_unate $when 12.2]
    }
  }
  append timing [output_arc S0 combinational negative_unate "" 5]
  set bundle_function ""
  set pin_function ""
  if {$form eq "table"} {
    set bundle_function "state_function : $read_mux;"
  } else {
    set pin_function "function : $read_mux;"
  }
  set lib [make_result_file "liberty_latch_write_condition.$instance.lib"]
  set f [open $lib w]
  puts $f [string map [list @cell@ [string toupper $instance] @storage@ $storage($form) \
    @bundle_function@ $bundle_function @pin_function@ $pin_function @timing@ $timing] $template]
  close $f
  read_liberty $lib
}

# Three paths share a launch tag and reconverge before the latch data pin.
set lib [make_result_file liberty_latch_write_condition.mux.lib]
set f [open $lib w]
set mux_arcs ""
foreach {pin when delay} {A {!X&!Y} 50 B {X&!Y} 350 C Y 700} {
  append mux_arcs [output_arc $pin combinational positive_unate $when $delay]
}
puts $f [format {library (mux) {
  delay_model : table_lookup; time_unit : "1ps";
  voltage_unit : "1V"; current_unit : "1mA";
  capacitive_load_unit (1, ff); pulling_resistance_unit : "1kohm";
  cell (MUX3) {
    pin (A) { direction : input; } pin (B) { direction : input; }
    pin (C) { direction : input; } pin (X) { direction : input; }
    pin (Y) { direction : input; }
    pin (Z) {
      direction : output; function : "(!X !Y A) | (X !Y B) | (Y C)"; %s
    }
  }
  cell (LAUNCH) {
    ff (IQ, IQN) { clocked_on : "CK"; next_state : "D"; }
    pin (CK) { direction : input; clock : true; } pin (D) { direction : input; }
    pin (Q) { direction : output; function : "IQ"; %s }
  }
  cell (CLOCK_BUFFER) {
    pin (A) { direction : input; }
    pin (Z) { direction : output; function : "A"; %s }
  }
}} $mux_arcs [output_arc CK rising_edge non_unate "" 60] [output_arc A combinational positive_unate "" 700]]
close $f
read_liberty $lib
read_verilog liberty_latch_write_condition.v
link_design top
create_clock -name c0 -period 1000 -waveform {0 650} [get_ports cp0]
create_clock -name c1 -period 1000 -waveform {400 900} [get_ports cp1]
create_clock -name ref -period 1000
set_output_delay 0 -clock ref [get_ports q*]

proc check_paths {through output clocks expected_ps {only_clock ""}} {
  set paths [find_timing_paths -through [get_pins $through] -to [get_ports $output] \
               -group_path_count 16 -endpoint_path_count 16]
  set observed {}
  foreach path $paths {
    set clock [get_property $path startpoint_clock]
    if {$only_clock ne "" && $clock ne $only_clock} { continue }
    set arrival [expr {[$path data_arrival_time] * 1e12}]
    if {![dict exists $observed $clock] || $arrival > [dict get $observed $clock]} {
      dict set observed $clock $arrival
    }
  }
  if {[lsort [dict keys $observed]] ne $clocks} {
    error "$through to $output: expected clocks {$clocks}, got $observed"
  }
  dict for {clock arrival} $observed {
    if {abs($arrival - $expected_ps) > 0.01} {
      error "$through to $output on $clock: expected $expected_ps ps, got $arrival ps"
    }
  }
}

set_case_analysis 1 [get_ports {s0 s1}]
foreach {at clocks expected default_expected} {
  300 c0      319.8 400
  700 c1      719.8 800
  450 {c0 c1} 550.0 630
  950 {}      {}    {}
} {
  set_input_delay $at -clock ref [get_ports d]
  foreach instance {table_01 table_10 latch_01 latch_10} {
    check_paths $instance/D q_$instance $clocks $expected
  }
  check_paths default_arc/D q_default $clocks $default_expected
}
puts "Both latch declarations and both clock group orders give the expected write paths."

# With both clocks open, only the selected word can pass the write to Q.
set_input_delay 450 -clock ref [get_ports d]
foreach {s0 s1 clock} {1 0 c0  0 1 c1} {
  set_case_analysis $s0 [get_ports s0]
  set_case_analysis $s1 [get_ports s1]
  foreach instance {table_01 table_10 latch_01 latch_10} {
    check_paths $instance/D q_$instance $clock 469.8
  }
}
puts "A single read select keeps the selected word's write path."

unset_case_analysis [get_ports s0]
set_case_analysis 0 [get_ports s1]
set_input_delay 950 -clock ref [get_ports s0]
foreach instance {table_01 table_10 latch_01 latch_10} {
  check_paths $instance/S0 q_$instance ref 955
}
puts "Read select reaches Q while both words are closed."

# The same c0 write sees different D->Q delays depending on the phase of c1.
create_clock -name c1 -period 1000 -waveform {200 500} [get_ports cp1]
set_case_analysis 1 [get_ports {s0 s1}]
foreach kind {network source} {
  if {$kind eq "network"} {
    set_clock_latency -min 0 [get_clocks c1]
    set_clock_latency -max 100 [get_clocks c1]
  } else {
    set_clock_latency -max 0 [get_clocks c1]
    set_clock_latency -source -early 0 [get_clocks c1]
    set_clock_latency -source -late 100 [get_clocks c1]
  }
  foreach {at expected} {160 179.8  350 450  550 650  620 639.8} {
    set_input_delay $at -clock ref [get_ports d]
    check_paths table_01/D q_table_01 c0 $expected c0
  }
}
# At 550 ps both endpoint waveforms are low, but an intermediate latency can put c1 high.
foreach late {800 1000} {
  set_clock_latency -source -late $late [get_clocks c1]
  set_input_delay 550 -clock ref [get_ports d]
  check_paths table_01/D q_table_01 c0 650 c0
}

# Only the middle mux arm arrives during the selected word's transparent window.
create_clock -name c0 -period 1000 -waveform {300 650} [get_ports cp0]
set_case_analysis 1 [get_ports s0]
set_case_analysis 0 [get_ports s1]
set_input_delay 100 -clock ref [get_ports d]

# Compare the maximum real write for each launch clock and its mux-arm predecessor.
proc check_mux {clocks expected arm args} {
  set worst {}
  foreach path [find_timing_paths -to [get_ports q_mux] -group_path_count 12 -endpoint_path_count 12 {*}$args] {
    set pins [lmap pin [[$path path] pins] {get_full_name $pin}]
    if {"mux_latch/D" ni $pins} { continue }
    set clock [get_property $path startpoint_clock]
    set arrival [expr {[$path data_arrival_time] * 1e12}]
    if {![dict exists $worst $clock] || $arrival > [lindex [dict get $worst $clock] 0]} {
      dict set worst $clock [list $arrival $pins]
    }
  }
  if {[lsort [dict keys $worst]] ne $clocks} { error "expected mux clocks {$clocks}, got $worst" }
  dict for {clock result} $worst {
    lassign $result arrival pins
    if {abs($arrival - $expected) > 0.01 || "select3/$arm" ni $pins} {
      error "$clock: expected arm $arm at $expected ps, got $arrival ps through $pins"
    }
  }
}

# Force the middle arm, then remove the constraints and check it still reaches Q.
set_case_analysis 1 [get_ports x]
set_case_analysis 0 [get_ports y]
check_mux c0 469.8 B
unset_case_analysis [get_ports {x y}]
check_mux c0 469.8 B

# The 520 ps enable path ranks first. The unique-edge report must also retain
# the 469.8 ps write through the middle data arm.
set_assigned_delay -cell -from [get_pins mux_latch/CP0] -to [get_pins mux_latch/Q] 220
check_mux c0 469.8 B -unique_edges_to_endpoint
set_assigned_delay -cell -from [get_pins mux_latch/CP0] -to [get_pins mux_latch/Q] 12.2

# A and C keep the extrema at 150 and 800 ps throughout these updates.
set_assigned_delay -cell -from [get_pins select3/B] -to [get_pins select3/Z] 410
check_mux c0 529.8 B
set_case_analysis 0 [get_ports x]
check_mux {} {} {}
unset_case_analysis [get_ports x]
check_mux c0 529.8 B

# With both words selected, the 451 ps arm gets the 100 ps both-open arc.
create_clock -name c0 -period 1000 -waveform {0 650} [get_ports cp0]
create_clock -name c1 -period 1000 -waveform {400 500} [get_ports cp1]
set_clock_latency -source -late 0 [get_clocks c1]
set_case_analysis 1 [get_ports {s0 s1}]
set_case_analysis 0 [get_ports y]
set_input_delay 450 -clock ref [get_ports d]
set_assigned_delay -cell -from [get_pins select3/A] -to [get_pins select3/Z] 1
set_case_analysis 0 [get_ports x]
check_mux {c0 c1} 551 A

# B arrives at 950 ps (both closed) or 510 ps (c0 only, 19.8 ps arc).
foreach {delay clocks arrival} {500 {} {}  60 c0 529.8} {
  set_assigned_delay -cell -from [get_pins select3/B] -to [get_pins select3/Z] $delay
  set_case_analysis 1 [get_ports x]
  check_mux $clocks $arrival B
  unset_case_analysis [get_ports x]
  check_mux {c0 c1} 551 A
}

# A propagated launch clock can reconverge before a flop's CK pin.
set ::sta_crpr_enabled 0
create_clock -name launch -period 1000 [get_ports launch]
set_propagated_clock [get_clocks launch]
create_clock -name c0 -period 1000 -waveform {300 650} [get_ports cp0]
set_case_analysis 0 [get_ports {cp1 s1 y}]
set_case_analysis 1 [get_ports s0]
set_output_delay 0 -clock ref [get_ports {q_ckmux q_ckbuf}]

# Forced B reaches CK at 350 ps and D at 410 ps. C reaches D at 760 ps.
set_case_analysis 1 [get_ports x]
check_paths ckmux_latch/D q_ckmux c0 429.8
set_case_analysis 1 [get_ports y]
check_paths ckmux_latch/D q_ckmux {} {}
unset_case_analysis [get_ports {x y}]
# With an unresolved clock mux, retain a safe upper bound on the legal B path.
set write [lindex [find_timing_paths -through [get_pins ckmux_latch/D] -to [get_ports q_ckmux]] 0]
if {$write eq "" || [$write data_arrival_time] < 429.79e-12} {
  error "the unforced launch clock lost the legal 429.8 ps write"
}
# A single clock buffer at 700 ps has no hidden legal launch.
check_paths ckbuf_latch/D q_ckbuf {} {}
set_assigned_delay -cell -from [get_pins ckbuf/A] -to [get_pins ckbuf/Z] 350
check_paths ckbuf_latch/D q_ckbuf c0 429.8
