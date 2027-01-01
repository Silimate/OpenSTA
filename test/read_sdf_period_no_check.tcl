# read_sdf PERIOD on pins without a Liberty period check
read_liberty nangate45_typ.lib.gz
read_verilog read_sdf_period_no_check.v
link_design top
create_clock -name clk -period 2 [get_ports clk]
read_sdf read_sdf_period_no_check.sdf
report_check_types -min_period
report_annotated_check -period -report_annotated -report_unannotated
