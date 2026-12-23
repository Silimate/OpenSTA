# report_power after delete_clock does not depend on an earlier report_power.
read_liberty gf180mcu_sram.lib.gz
read_liberty asap7_small.lib.gz
read_liberty asap7_seq.lib.gz
read_verilog power_annotated_leaf.v
link_design power_annotated_leaf
set_power_activity -input -density 0.01 -duty 0.5

create_clock -name clk -period 10 [get_ports clk]
delete_clock clk
report_power

create_clock -name clk -period 10 [get_ports clk]
sta::redirect_string_begin
report_power
sta::redirect_string_end
delete_clock clk
report_power
