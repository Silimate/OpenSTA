# report_power on one annotated leaf matches the design-wide sweep.
read_liberty gf180mcu_sram.lib.gz
read_liberty asap7_small.lib.gz
read_liberty asap7_seq.lib.gz
read_verilog power_annotated_leaf.v
link_design power_annotated_leaf
create_clock -name clk -period 10 [get_ports clk]
set_load 0.05 [all_outputs]
set_power_activity -input_ports {en te} -activity 0.1 -duty 0.2
set_power_activity -pins [get_pins {icg/ENA icg/SE ff_gated/D ff_free/D}] \
  -activity 0.2 -duty 0.5
set_power_activity -pins [get_pins -filter "direction==input" sram/*] \
  -activity 0.2 -duty 0.5

proc report_leaf_power { inst } {
  unset_power_activity -input
  report_power -instances $inst
  sta::redirect_string_begin
  report_power
  sta::redirect_string_end
  report_power -instances $inst
}

report_leaf_power sram
report_leaf_power ff_gated
report_leaf_power ff_free

# The sweep applies a manual activity setting on a gated clock.
set_power_activity -pins ff_gated/CLK -activity 0.4 -duty 0.1
report_leaf_power ff_gated

# A design-wide sweep reaches this toggling register and warns about convergence.
make_instance toggle DFFHQNx1_ASAP7_75t_R
make_net feedback
connect_pin feedback toggle/QN
connect_pin feedback toggle/D
connect_pin gclk toggle/CLK

# A clock buffer needs to propagate its measured input to its output locally.
make_instance clk_buf BUFx2_ASAP7_75t_R
make_net buffered_clk
disconnect_pin gclk ff_gated/CLK
connect_pin gclk clk_buf/A
connect_pin buffered_clk clk_buf/Y
connect_pin buffered_clk ff_gated/CLK

# The sweep does not visit an ungated clock, so this buffer's output keeps the clock rate.
make_instance free_buf BUFx2_ASAP7_75t_R
make_net buffered_free_clk
connect_pin clk free_buf/A
connect_pin buffered_free_clk free_buf/Y

# No measured leaf should trigger the sweep.
read_saif -scope top power_annotated_leaf.saif
report_leaf_power ff_gated
report_leaf_power clk_buf
report_leaf_power free_buf

# The period still limits the flop output when the clock rate is measured.
create_clock -name clk -period 200 [get_ports clk]
report_leaf_power ff_gated
create_clock -name clk -period 10 [get_ports clk]

# The pin measurement still applies when no clock edge reaches it in timing.
set_case_analysis rising icg/CLK
set_case_analysis falling ff_gated/CLK
report_leaf_power ff_gated

# An unconnected data input gets the same default activity as a sweep root.
unset_power_activity -pins ff_gated/D
disconnect_pin {d[0]} ff_gated/D
report_leaf_power ff_gated
