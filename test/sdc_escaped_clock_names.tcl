# Clock names written with backslash escapes in SDC queries
# (sta_sdc_name_folding): a query that matches no clock is retried with the
# escapes dropped.
source helpers.tcl
read_liberty sdc_name_folding.lib
read_verilog sdc_escaped_clock_names.v
link_design sdc_escaped_clock_names

proc show { cmd } {
  set names {}
  foreach_in_collection obj [eval $cmd] {
    lappend names [get_name $obj]
  }
  puts "$cmd -> {[lsort $names]}"
}

proc show_sdc {} {
  set sdc_file [make_result_file sdc_escaped_clock_names.sdc]
  write_sdc -no_timestamp $sdc_file
  report_file $sdc_file
}

set sta_continue_on_error 1

puts "######## read_sdc, sta_sdc_name_folding 0 ########"
set sta_sdc_name_folding 0
read_sdc sdc_escaped_clock_names.sdc
show_sdc

puts "######## read_sdc, sta_sdc_name_folding 1 ########"
# Relinking clears the constraints.
read_verilog sdc_escaped_clock_names.v
link_design sdc_escaped_clock_names
set sta_sdc_name_folding 1
read_sdc sdc_escaped_clock_names.sdc
show_sdc

puts "######## get_clocks ########"
show {get_clocks {u_blk\/clk*}}
show {get_clocks {no_such\/clk}}
show {get_clocks -regexp {gen_clk\[0\]}}
show {get_clocks -regexp {no_such\/clk}}

puts "######## a clock defined with the escape ########"
create_clock -name {u_esc\/clk} -period 5
show {get_clocks {u_esc/clk}}

puts "######## exact names win ########"
create_clock -name {u_blk\/clk_g} -period 4
show {get_clocks {u_blk\/clk_g}}
show {get_clocks {u_blk/clk_g}}

puts "######## ambiguous names stay unresolved ########"
create_clock -name {u_amb\/x/clk} -period 3
create_clock -name {u_amb/x\/clk} -period 3
show {get_clocks {u_amb/x/clk}}
show {get_clocks {u_amb/x/*}}

puts "######## sta_case_insensitive_matching 1 ########"
set sta_case_insensitive_matching 1
show {get_clocks {U_BLK\/FF}}
show {get_clocks {u_amb/x/clk}}
set_input_delay 1 -clock {gen_clk\[0\]} [get_ports d]
set_input_delay 1 -clock {no_such\/clk} [get_ports d]
