# write_instance_sdc writes one SDC per hierarchical instance.
# Covers clocks through ports, a second clock on a port, a generated clock, a
# virtual clock, clock groups and boundary delays. write_instance_sdc is the
# first command that needs timing.
source helpers.tcl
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
