# disconnect_pin on a load inside a hierarchical instance after read_spef
# deletes the reduced parasitics of the driver on the highest net.
read_liberty ../examples/nangate45_typ.lib.gz
read_verilog spef_disconnect_hier_pin.v
link_design top
read_spef spef_disconnect_hier_pin.spef
report_dcalc -from u1/A -to u1/Z
disconnect_pin s2/a s2/u/A
report_dcalc -from u1/A -to u1/Z
