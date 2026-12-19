# set_assigned_delay/check values stay on an instance swapped for an equivalent cell
source "helpers.tcl"
read_liberty ../examples/nangate45_slow.lib.gz
read_verilog ../examples/example1.v
link_design top
create_clock -name clk -period 10 {clk1 clk2 clk3}
set_assigned_delay -cell -from u1/A -to u1/Z 0.5
set_assigned_check -setup -from r3/CK -to r3/D 0.3

proc report_assigned { label } {
  puts $label
  with_output_to_variable report {
    report_checks -through u1/Z -format full -digits 3
  }
  foreach line [split $report "\n"] {
    if { [regexp {u1/Z|setup time} $line] } {
      puts $line
    }
  }
}

report_assigned "original"
replace_cell u1 NangateOpenCellLibrary_slow/BUF_X4
replace_cell r3 NangateOpenCellLibrary_slow/DFF_X2
report_assigned "replaced"
unset_assigned_delay -cell -from u1/A -to u1/Z
unset_assigned_check -setup -from r3/CK -to r3/D
report_assigned "unset"
