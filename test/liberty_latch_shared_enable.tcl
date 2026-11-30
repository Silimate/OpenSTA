read_liberty liberty_latch_shared_enable.lib
read_verilog liberty_latch_shared_enable.v
link_design top
create_clock -name cp -period 1000 -waveform {0 650} [get_ports cp]
create_clock -name ref -period 1000
set_input_delay 300 -clock ref [get_ports d]
set_output_delay 0 -clock ref [get_ports {q0 q1}]

# D arrives while CP is high. Only the selected latch is transparent.
foreach select {0 1} {
  set_case_analysis $select [get_ports s]
  foreach q {q0 q1} {
    foreach path [find_timing_paths -through [get_pins u/D] -to [get_ports $q]] {
      puts "S=$select: D reaches $q on [get_property $path startpoint_clock]"
    }
  }
}
