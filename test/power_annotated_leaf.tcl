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
