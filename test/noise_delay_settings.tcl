# report_noise_delays and annotate_noise_delays follow their -min/-max and ratio args
source "helpers.tcl"
suppress_msg 1212 1645
read_liberty asap7_simple.lib.gz
read_verilog ../examples/noise_delay1.v
link_design top
read_spef -keep_capacitive_coupling ../examples/noise_delay1.spef
sta::set_delay_calculator prima
source ../examples/noise_delay1.sdc

proc report_l4 { label } {
  puts $label
  with_output_to_variable report {
    report_checks -from in1 -unconstrained -path_delay max \
      -fields {input_pin noise_delay} -digits 1
  }
  foreach line [split $report "\n"] {
    if { [regexp {l4/B} $line] } {
      puts $line
    }
  }
}

puts "report -max"
report_noise_delays -max -digits 1
puts "report -min"
report_noise_delays -min -digits 1
puts "report high ratio"
report_noise_delays -min_coupling_sum_ratio 100 -digits 1
annotate_noise_delays
report_l4 "annotated"
with_output_to_variable covered { report_noise_delays -max }
report_l4 "after report -max"
annotate_noise_delays
report_l4 "annotated again"
