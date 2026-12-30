# Required times follow incremental changes to the paths that crpr prunes.
read_liberty ../examples/nangate45_typ.lib.gz
read_verilog crpr_incr_required.v
link_design top
create_clock -name clk -period 4 [get_ports clk]
set_propagated_clock [get_clocks clk]
set_timing_derate -early 0.8
set_timing_derate -late 1.2

proc wire_delay { from to delay } {
  set_assigned_delay -net -max -from $from -to $to $delay
}

proc report_slacks { label } {
  puts "$label [get_property [get_pins u1/ZN] slack_max] [get_property [get_pins u2/A1] slack_max]"
}

wire_delay r1/Q u1/A1 0.5
wire_delay r2/Q u1/A2 0.3
wire_delay r3/Q u2/A2 0.53
report_slacks "r1 and r3 kept at u2"
wire_delay r3/Q u2/A2 2.0
report_slacks "r1 pruned at u2"
# r2 replaces r1 at u1 and is pruned at u2.
wire_delay r2/Q u1/A2 0.8
report_slacks "r2 pruned at u2"
# Changing the clock groups keeps the required times that are still to be found.
wire_delay u1/ZN u2/A1 0.4
set_clock_groups -asynchronous -group [get_clocks clk]
report_slacks "later at u2 with clock groups"
