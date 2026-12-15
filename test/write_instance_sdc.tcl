# write_instance_sdc writes one SDC per hierarchical instance.
# Covers clocks through ports, a second clock on a port, a generated clock, a
# virtual clock, clock groups, boundary delays and the exceptions that cross
# an instance boundary. write_instance_sdc is the first command that needs
# timing.
source helpers.tcl
read_liberty ../examples/nangate45_slow.lib.gz
read_verilog write_instance_sdc.v
link_design instance_sdc_top

create_clock -name clk -period 10 [get_ports clk]
create_clock -name clk2 -period 7 [get_ports clk2]
create_clock -name clk2_slow -period 14 -add [get_ports clk2]
create_clock -name vclk -period 10
create_generated_clock -name clk_div -source [get_ports clk] -divide_by 2 \
  [get_pins u_div/div_reg/Q]
set_clock_groups -asynchronous -name async -group {clk clk_div vclk} \
  -group {clk2 clk2_slow}
set_input_delay -clock vclk 1 [get_ports {a b rst}]
set_output_delay -clock clk2 2 [get_ports {y z}]

# rst reaches only u_src/rst, so u_src gets -from its port rst
set_false_path -from [get_ports rst]
# From a register in one instance to a register in another
set_multicycle_path 2 -setup -from [get_cells u_src/q_reg] -to [get_cells u_dst/r_reg]
# Through a hierarchical pin of an instance
set_false_path -through [get_pins u_dst/en] -to [get_cells u_dst/r_reg]
# No -to: ends at the clocks of the instance it is written for
set_max_delay 4 -from [get_ports b]
# Covers only one of the two start points in front of u_dst/d
set_multicycle_path 3 -setup -from [get_ports b] -through [get_pins u_and/ZN]
# Through a net outside u_dst that reaches it through a port
set_false_path -through [get_nets w] -to [get_cells u_dst/u_core/s_reg]
# Through an instance: in u_core's own SDC, through all of its ports
set_multicycle_path 2 -hold -through [get_cells u_dst/u_core] \
  -to [get_cells u_dst/u_core/s_reg]
# Through a leaf pin: written as the pin of the instance that stands for it
set_false_path -hold -through [get_pins u_dst/u_core/u_mix/A1]
# Only inside one instance
set_min_delay 0.1 -to [get_cells u_dst/u_core/s_reg]

set dir [make_result_file write_instance_sdc]
file delete -force $dir
write_instance_sdc -comment "from the test" $dir
foreach file {u_div.sdc u_src.sdc u_dst.sdc u_dst/u_core.sdc instance_sdc.rpt
              index.json} {
  puts "==== $file"
  report_file [file join $dir $file]
}

# Listed instances by name; one that is not hierarchical is skipped
file delete -force $dir
write_instance_sdc -instances {u_dst/u_core u_and nothing} -setup_only \
  -output_delay_fraction 0.25 -input_delay_derate 0.5 $dir
puts "files: [lsort [glob -tails -directory $dir *]]"
report_file [file join $dir u_dst/u_core.sdc]

# A listed instance object; a fraction of the period for the inputs, and the
# hold delays kept
file delete -force $dir
write_instance_sdc -instances [get_cells u_src] -input_delay_fraction 0.3 \
  -output_delay_derate 2 $dir
report_file [file join $dir u_src.sdc]
