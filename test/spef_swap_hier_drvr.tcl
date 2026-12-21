# Swapping the driver of a hierarchical net updates the drivers of every
# net connected to it, so later load edits rebuild the new driver's model.
read_liberty ../examples/nangate45_typ.lib.gz
read_verilog spef_swap_hier_drvr.v
link_design top
read_spef spef_swap_hier_drvr.spef

proc report_pi { inst } {
  with_output_to_variable dcalc "report_dcalc -from $inst/A -to $inst/Z -max"
  puts "$inst [lindex [regexp -inline {Pi model[^\n]*} $dcalc] 0]"
}

report_pi d1
# One load edit on each net caches its drivers.
disconnect_pin n1 u1/A
disconnect_pin n2 u3/A
disconnect_pin s/a s/u2/A
# n1 and n2 connect through s.
disconnect_pin n1 d1/Z
connect_pin n2 d2/Z
report_pi d2
disconnect_pin n2 u2/A
report_pi d2
disconnect_pin s/a s/u1/A
report_pi d2
