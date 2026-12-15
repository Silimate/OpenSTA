# write_instance_sdc writes one SDC per hierarchical instance.
# Covers clocks through ports, a second clock on a port, a generated clock and
# clock groups. write_instance_sdc is the first command that needs timing.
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
