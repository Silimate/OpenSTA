# Incremental delay calc from a negative gate delay (slow input, light load).
read_liberty ../examples/nangate45_fast.lib.gz
read_verilog dcalc_incr_negative_delay.v
link_design top
# Leave the falling output as the only delay that changes.
set_assigned_delay -cell -rise -from u1/A -to u1/ZN 0.05
set_input_transition 0.4 [get_ports in]
report_checks -unconstrained -fall_to out -digits 3
set_input_transition 0.1 [get_ports in]
report_checks -unconstrained -fall_to out -digits 3
