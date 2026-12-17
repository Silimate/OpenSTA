# write_instance_sdc writes one SDC per hierarchical instance.
# Covers clocks through ports, a second clock on a port, a generated clock, a
# virtual clock, clock groups, boundary delays and the exceptions that cross
# an instance boundary. write_instance_sdc is the first command that needs
# timing.
source helpers.tcl
# A first library with other slew thresholds than the cells' library
read_liberty write_instance_sdc_first.lib
read_liberty ../examples/nangate45_slow.lib.gz
read_verilog write_instance_sdc.v
link_design instance_sdc_top
source write_instance_sdc.sdc

set dir [make_result_file write_instance_sdc]
file delete -force $dir
write_instance_sdc -comment "from the test" $dir
foreach file {u_div.sdc u_src.sdc u_dst.sdc u_dst/u_core.sdc instance_sdc.rpt
              index.json} {
  puts "==== $file"
  report_file [file join $dir $file]
}

# Each instance timed alone with its SDC has the slack it has in the design:
# its inputs have the slew and its outputs the load they have there.
proc register_slacks { prefix cells } {
  set slacks {}
  foreach cell $cells {
    set pin [get_pins $prefix$cell/D]
    lappend slacks [get_property $pin slack_max] [get_property $pin slack_min]
  }
  return $slacks
}
proc same_slacks { slacks1 slacks2 } {
  foreach slack1 $slacks1 slack2 $slacks2 {
    if { $slack1 != $slack2 && abs($slack1 - $slack2) > 0.001 } {
      return 0
    }
  }
  return 1
}
set blocks {
  u_src instance_sdc_src {q_reg valid_reg}
  u_dst instance_sdc_dst {r_reg u_core/s_reg}
  u_dst/u_core instance_sdc_core {s_reg}
}
foreach {inst module cells} $blocks {
  set in_design($inst) [register_slacks $inst/ $cells]
}
foreach {inst module cells} $blocks {
  read_verilog write_instance_sdc.v
  link_design $module
  read_sdc [file join $dir $inst.sdc]
  set same [same_slacks [register_slacks "" $cells] $in_design($inst)]
  puts "$inst alone: [expr {$same ? "same slacks" : "different slacks"}]"
}
read_verilog write_instance_sdc.v
link_design instance_sdc_top
source write_instance_sdc.sdc

# Exceptions that cover only some of the logic in front of a port are left off
# it and reported.
# From a register in one instance to a register in another
set_multicycle_path 2 -setup -from [get_cells u_src/q_reg] -to [get_cells u_dst/r_reg]
# No -to: ends at the clocks of the instance it is written for
set_max_delay 4 -from [get_ports b]
# Covers only one of the two start points in front of u_dst/d
set_multicycle_path 3 -setup -from [get_ports b] -through [get_pins u_and/ZN]
file delete -force $dir
write_instance_sdc $dir
puts "==== instance_sdc.rpt"
report_file [file join $dir instance_sdc.rpt]
report_file [file join $dir u_dst.sdc]

# Listed instances, by name and as an object. One that is not hierarchical is
# skipped.
file delete -force $dir
write_instance_sdc -instances [list u_dst/u_core u_and nothing [get_cells u_src]] $dir
puts "files: [lsort [glob -tails -directory $dir *]]"

# Setup delays only, the output ones a share of the clock period, and a derate
file delete -force $dir
write_instance_sdc -instances u_dst/u_core -setup_only \
  -output_delay_fraction 0.25 -input_delay_derate 0.5 $dir
report_file [file join $dir u_dst/u_core.sdc]

# A share of the clock period for the inputs; the hold delays are kept
file delete -force $dir
write_instance_sdc -instances u_src -input_delay_fraction 0.3 \
  -output_delay_derate 2 $dir
report_file [file join $dir u_src.sdc]
