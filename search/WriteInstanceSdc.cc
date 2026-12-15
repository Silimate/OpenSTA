// OpenSTA, Static Timing Analyzer
// Copyright (c) 2026, Silimate, Inc.
//
// This program is free software: you can redistribute it and/or modify
// it under the terms of the GNU General Public License as published by
// the Free Software Foundation, either version 3 of the License, or
// (at your option) any later version.
//
// This program is distributed in the hope that it will be useful,
// but WITHOUT ANY WARRANTY; without even the implied warranty of
// MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the
// GNU General Public License for more details.
//
// You should have received a copy of the GNU General Public License
// along with this program. If not, see <https://www.gnu.org/licenses/>.
//
// The origin of this software must not be misrepresented; you must not
// claim that you wrote the original software.
//
// Altered source versions must be plainly marked as such, and must not be
// misrepresented as being the original software.
//
// This notice may not be removed or altered from any source distribution.

#include "search/WriteInstanceSdc.hh"

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <map>
#include <tuple>
#include <unordered_set>
#include <vector>

#include "Clock.hh"
#include "ClockGroups.hh"
#include "Format.hh"
#include "Graph.hh"
#include "Mode.hh"
#include "Network.hh"
#include "NetworkCmp.hh"
#include "Path.hh"
#include "PortDirection.hh"
#include "Report.hh"
#include "Scene.hh"
#include "Sdc.hh"
#include "Search.hh"
#include "Sta.hh"
#include "StringUtil.hh"
#include "Units.hh"

namespace sta {

using OptTime = std::optional<double>;

// One Tcl word that reads back as text: braces, unless the text has a
// character that braces cannot hold.
static std::string
tclWord(std::string_view text)
{
  if (text.find_first_of("{}\\\n") == std::string_view::npos)
    return "{" + std::string(text) + "}";
  std::string word = "\"";
  for (char ch : text) {
    if (ch == '\n')
      word += "\\n";
    else {
      if (ch == '\\' || ch == '"' || ch == '$' || ch == '[')
        word += '\\';
      word += ch;
    }
  }
  return word + "\"";
}

// For example [get_ports {name}].
static std::string
getObject(std::string_view get_cmd,
          std::string_view name)
{
  return "[" + std::string(get_cmd) + " " + tclWord(name) + "]";
}

static std::string
join(const StringSeq &words,
     std::string_view separator = " ")
{
  std::string line;
  for (const std::string &word : words) {
    if (!line.empty())
      line += separator;
    line += word;
  }
  return line;
}

static std::string
tclList(const StringSeq &objects)
{
  return "[list " + join(objects) + "]";
}

static std::string
jsonString(std::string_view text)
{
  std::string out = "\"";
  for (char ch : text) {
    if (ch == '\\' || ch == '"')
      out += '\\';
    if (ch == '\n')
      out += "\\n";
    else if (ch == '\t')
      out += "\\t";
    else
      out += ch;
  }
  return out + "\"";
}

static void
keepMin(OptTime &time,
        double other)
{
  time = time ? std::min(*time, other) : other;
}

static void
keepMax(OptTime &time,
        double other)
{
  time = time ? std::max(*time, other) : other;
}

static void
addUnique(ConstClockSeq &clks,
          const Clock *clk)
{
  if (std::find(clks.begin(), clks.end(), clk) == clks.end())
    clks.push_back(clk);
}

////////////////////////////////////////////////////////////////

class WriteInstanceSdc : public StaState
{
public:
  WriteInstanceSdc(const WriteInstanceSdcOptions &options,
                   const Scene *scene,
                   Sta *sta);
  void write(const std::string &dir,
             const InstanceSeq &instances);

private:
  // A pin of the instance being written.
  struct InstancePort
  {
    const Pin *pin;
    std::string name;
    bool is_input;
    bool is_output;
    // The leaf pins and top level ports that drive the port's net, and the
    // first of them, whose timing the delays are read from.
    PinSeq drivers;
    const Pin *driver;
    // The clocks that travel through the port as a clock, and those of them
    // that come from a driver outside the instance.
    ConstClockSeq clocks;
    ConstClockSeq entering_clocks;
  };
  // Hold and setup times at a pin for one clock edge and transition.
  struct Required
  {
    OptTime hold;
    OptTime setup;
  };
  // An input or output delay, early and late, relative to a clock edge.
  struct DelayRow
  {
    const Clock *clk;
    bool clk_fall;
    const RiseFall *rf;
    OptTime early;
    OptTime late;
  };
  // What write() needs of one instance.
  struct InstanceSdc
  {
    std::string path;
    std::string module;
    std::string sdc;
    StringSeq clocks;
    StringSeq notes;
    size_t delay_count;
  };
  using ClockPorts = std::vector<std::pair<const Clock*,
                                           std::vector<const InstancePort*>>>;
  // By launching clock, clock edge and data transition.
  using Requireds = std::map<std::tuple<const Clock*, const RiseFall*, const RiseFall*>,
                             Required>;

  void collectInstances(const Instance *parent,
                        InstanceSeq &instances) const;
  InstanceSdc instanceSdc(const Instance *inst);
  void findPorts();
  PinSeq netDrivers(const Pin *pin) const;
  std::string relativeName(std::string_view path_name) const;
  std::string relative(const Pin *pin) const;
  double scaled(float time) const;
  std::string timeText(double time) const;
  bool isPresent(const Clock *clk) const;
  std::string captureClockName(const Clock *clk) const;

  std::string clockLine(std::string_view name,
                        const Clock *clk,
                        std::string_view targets,
                        bool add) const;
  ClockPorts portClocks() const;
  StringSeq portClockLines(const ClockPorts &entering) const;
  StringSeq insideClockLines(const ClockPorts &entering);
  std::string generatedClockLine(const Clock *clk,
                                 const ClockPorts &entering,
                                 const std::string &targets);
  std::string generatedClockOptions(const Clock *clk) const;
  StringSeq captureClockLines(const ConstClockSeq &captures,
                              StringSeq &false_path_lines) const;
  StringSeq groupLines(const ConstClockSeq &captures) const;

  std::vector<DelayRow> inputRows(const InstancePort &port) const;
  Requireds tightestRequireds(const InstancePort &port) const;
  std::vector<DelayRow> outputRows(const InstancePort &port) const;
  StringSeq delayLines(ConstClockSeq &launches,
                       ConstClockSeq &captures) const;
  void addDelayLines(const InstancePort &port,
                     DelayRow row,
                     bool is_input,
                     StringSeq &lines,
                     ConstClockSeq &clks) const;

  // The call.
  WriteInstanceSdcOptions options_;
  const Scene *scene_;
  const Mode *mode_;
  const Sdc *sdc_;
  double time_scale_;

  // The instance being written.
  const Instance *inst_;
  std::string path_;
  std::vector<InstancePort> ports_;
  // The clocks its SDC defines, capture clocks aside.
  ConstClockSeq present_;
  StringSeq notes_;
};

void
writeInstanceSdc(const std::string &dir,
                 const InstanceSeq &instances,
                 const WriteInstanceSdcOptions &options,
                 const Scene *scene,
                 Sta *sta)
{
  // findRequireds puts required times on the paths. The graph must exist
  // before the writer copies the state.
  sta->ensureGraph();
  sta->findRequireds();
  sta->ensureClkArrivals();
  WriteInstanceSdc writer(options, scene, sta);
  writer.write(dir, instances);
}

WriteInstanceSdc::WriteInstanceSdc(const WriteInstanceSdcOptions &options,
                                   const Scene *scene,
                                   Sta *sta) :
  StaState(sta),
  options_(options),
  scene_(scene),
  mode_(scene->mode()),
  sdc_(scene->sdc()),
  time_scale_(units_->timeUnit()->scale()),
  inst_(nullptr)
{
}

void
WriteInstanceSdc::write(const std::string &dir,
                        const InstanceSeq &instances)
{
  InstanceSeq insts = instances;
  if (insts.empty())
    collectInstances(network_->topInstance(), insts);

  std::filesystem::create_directories(dir);
  StringSeq index_lines;
  std::string report;
  for (const Instance *inst : insts) {
    if (inst == network_->topInstance() || network_->isLeaf(inst))
      continue;
    InstanceSdc instance = instanceSdc(inst);
    std::string sdc_file = instance.path + ".sdc";
    // An escaped instance name can hold anything: never write outside dir.
    std::filesystem::path relative_file
      = std::filesystem::path(sdc_file).lexically_normal();
    if (relative_file.is_absolute() || *relative_file.begin() == "..") {
      report_->warn(2303, "write_instance_sdc: {} is not written; its name would"
                    " put the file outside {}.", instance.path, dir);
      continue;
    }
    std::filesystem::path file = std::filesystem::path(dir) / relative_file;
    std::filesystem::create_directories(file.parent_path());
    std::ofstream stream(file);
    stream << instance.sdc;
    stream.close();
    if (!stream)
      report_->error(2301, "write_instance_sdc: cannot write {}.", file.string());

    report += sta::format("{} (module {}): clocks {{{}}}, {} boundary delays\n",
                          instance.path, instance.module, join(instance.clocks),
                          instance.delay_count);
    for (const std::string &note : instance.notes)
      report += "  " + note + "\n";
    index_lines.push_back(sta::format("  {}: {{\"module\": {}, \"sdc\": {}}}",
                                      jsonString(instance.path),
                                      jsonString(instance.module),
                                      jsonString(relative_file.string())));
  }
  // Written last, so they never describe files that failed to be written.
  std::string index = "{\n" + join(index_lines, ",\n") + "\n}\n";
  for (const auto &[name, text] : {std::pair{"instance_sdc.rpt", &report},
                                   std::pair{"index.json", &index}}) {
    std::string file = dir + "/" + name;
    std::ofstream stream(file);
    stream << *text;
    stream.close();
    if (!stream)
      report_->error(2302, "write_instance_sdc: cannot write {}.", file);
  }
}

// Every hierarchical instance below parent, parents first.
void
WriteInstanceSdc::collectInstances(const Instance *parent,
                                   InstanceSeq &instances) const
{
  InstanceChildIterator *child_iter = network_->childIterator(parent);
  while (child_iter->hasNext()) {
    Instance *child = child_iter->next();
    if (!network_->isLeaf(child)) {
      instances.push_back(child);
      collectInstances(child, instances);
    }
  }
  delete child_iter;
}

WriteInstanceSdc::InstanceSdc
WriteInstanceSdc::instanceSdc(const Instance *inst)
{
  inst_ = inst;
  path_ = sdc_network_->pathName(inst);
  notes_.clear();
  present_.clear();
  findPorts();

  ClockPorts entering = portClocks();
  for (const auto &[clk, clk_ports] : entering)
    present_.push_back(clk);
  StringSeq clock_lines = portClockLines(entering);
  StringSeq inside_lines = insideClockLines(entering);
  ConstClockSeq launches, captures;
  StringSeq delay_lines = delayLines(launches, captures);
  // A clock that launches or captures a boundary path without entering the
  // instance is a virtual clock.
  for (const ConstClockSeq *clks : {&launches, &captures}) {
    for (const Clock *clk : *clks) {
      if (!isPresent(clk)) {
        clock_lines.push_back(clockLine(clk->name(), clk, "", false));
        present_.push_back(clk);
      }
    }
  }
  StringSeq capture_false_paths;
  StringSeq capture_lines = captureClockLines(captures, capture_false_paths);

  InstanceSdc result;
  result.path = path_;
  result.module = network_->cellName(inst);
  result.notes = notes_;
  result.delay_count = delay_lines.size();
  for (const Clock *clk : present_)
    result.clocks.push_back(clk->name());
  result.sdc = sta::format("# Generated by write_instance_sdc\n"
                           "# Instance: {} (module {})\n",
                           path_, result.module);
  if (!options_.comment.empty())
    result.sdc += "# " + options_.comment + "\n";
  result.sdc += "set_units -time " + units_->timeUnit()->scaleAbbrevSuffix() + "\n";
  for (const StringSeq &lines : {clock_lines, capture_lines, inside_lines,
                                 groupLines(captures), delay_lines,
                                 capture_false_paths}) {
    for (const std::string &line : lines)
      result.sdc += line + "\n";
  }
  return result;
}

////////////////////////////////////////////////////////////////
//
// Boundary and names
//
////////////////////////////////////////////////////////////////

void
WriteInstanceSdc::findPorts()
{
  ports_.clear();
  InstancePinIterator *pin_iter = network_->pinIterator(inst_);
  while (pin_iter->hasNext()) {
    const Pin *pin = pin_iter->next();
    PortDirection *dir = network_->direction(pin);
    PinSeq drivers = netDrivers(pin);
    // A bidirectional port is both.
    InstancePort port{pin, sdc_network_->portName(pin), dir->isAnyInput(),
                      dir->isAnyOutput(),
                      drivers, drivers.empty() ? nullptr : drivers[0], {}, {}};
    ClockSet clks, entering_clks;
    for (const Pin *driver : drivers) {
      ClockSet driver_clks = search_->clocks(driver, mode_);
      // A clock's source pin carries it even before an arrival is found there.
      ClockSet *pin_clks = sdc_->findLeafPinClocks(driver);
      if (pin_clks)
        driver_clks.insert(pin_clks->begin(), pin_clks->end());
      clks.insert(driver_clks.begin(), driver_clks.end());
      // A bidirectional port can be driven from inside the instance. A clock
      // from there does not enter: it keeps its definition inside.
      if (!network_->isInside(driver, inst_))
        entering_clks.insert(driver_clks.begin(), driver_clks.end());
    }
    port.clocks.assign(clks.begin(), clks.end());
    port.entering_clocks.assign(entering_clks.begin(), entering_clks.end());
    ports_.push_back(port);
  }
  delete pin_iter;
}

// The leaf pins and top level ports that drive a pin of the instance.
PinSeq
WriteInstanceSdc::netDrivers(const Pin *pin) const
{
  const Net *net = network_->net(pin);
  if (net == nullptr) {
    // Nothing outside: the net inside the instance.
    const Term *term = network_->term(pin);
    if (term)
      net = network_->net(term);
  }
  PinSet *drivers = net ? network_->drivers(net) : nullptr;
  return drivers ? PinSeq(drivers->begin(), drivers->end()) : PinSeq();
}

// The name of an object below the instance, relative to it.
std::string
WriteInstanceSdc::relativeName(std::string_view path_name) const
{
  return std::string(path_name.substr(path_.size() + 1));
}

// The SDC expression for an object inside the instance, "" for one outside.
// A pin of the instance itself is a port.
std::string
WriteInstanceSdc::relative(const Pin *pin) const
{
  const Instance *pin_inst = network_->instance(pin);
  if (pin_inst == inst_)
    return getObject("get_ports", sdc_network_->portName(pin));
  else if (network_->isInside(pin_inst, inst_))
    return getObject("get_pins", relativeName(sdc_network_->pathName(pin)));
  else
    return "";
}

double
WriteInstanceSdc::scaled(float time) const
{
  return time / time_scale_;
}

std::string
WriteInstanceSdc::timeText(double time) const
{
  return sta::format("{:.4f}", time);
}

// The virtual clock that captures the output paths launched by clk, under a
// name no clock of the design has.
std::string
WriteInstanceSdc::captureClockName(const Clock *clk) const
{
  std::string name = clk->name() + "_sdc_capture";
  while (sdc_->findClock(name))
    name += "_";
  return name;
}

bool
WriteInstanceSdc::isPresent(const Clock *clk) const
{
  return std::find(present_.begin(), present_.end(), clk) != present_.end();
}

////////////////////////////////////////////////////////////////
//
// Clocks
//
////////////////////////////////////////////////////////////////

// A create_clock with the period and waveform of clk. add keeps the clocks
// already on its pins.
std::string
WriteInstanceSdc::clockLine(std::string_view name,
                            const Clock *clk,
                            std::string_view targets,
                            bool add) const
{
  StringSeq edges;
  for (float edge : clk->waveform())
    edges.push_back(timeText(scaled(edge)));
  std::string line = sta::format("create_clock -name {} -period {} -waveform {{{}}}",
                                 tclWord(name), timeText(scaled(clk->period())),
                                 join(edges));
  if (add)
    line += " -add";
  if (!targets.empty())
    line += " " + std::string(targets);
  return line;
}

// The clocks that enter through a port, with their ports, in port order.
WriteInstanceSdc::ClockPorts
WriteInstanceSdc::portClocks() const
{
  ClockPorts entering;
  for (const InstancePort &port : ports_) {
    if (port.is_input) {
      for (const Clock *clk : port.entering_clocks) {
        auto found = std::find_if(entering.begin(), entering.end(),
                                  [=] (const auto &entry) {
                                    return entry.first == clk;
                                  });
        if (found == entering.end())
          entering.push_back({clk, {&port}});
        else
          found->second.push_back(&port);
      }
    }
  }
  return entering;
}

StringSeq
WriteInstanceSdc::portClockLines(const ClockPorts &entering) const
{
  StringSeq lines;
  std::unordered_set<const InstancePort*> clocked_ports;
  for (const auto &[clk, clk_ports] : entering) {
    // A second clock through a port is added to the first.
    bool add = false;
    StringSeq targets;
    for (const InstancePort *port : clk_ports) {
      add |= !clocked_ports.insert(port).second;
      targets.push_back(getObject("get_ports", port->name));
    }
    lines.push_back(clockLine(clk->name(), clk, tclList(targets), add));
  }
  return lines;
}

// The clocks defined inside the instance, on a pin in it or on one of its
// outputs, keep their definition.
StringSeq
WriteInstanceSdc::insideClockLines(const ClockPorts &entering)
{
  StringSeq lines;
  ConstClockSeq inside;
  for (const Clock *clk : sdc_->clocks()) {
    StringSeq targets;
    for (const Pin *pin : sortByPathName(&clk->pins(), sdc_network_)) {
      // A clock defined on an input of the instance enters through it.
      bool is_input_port = network_->instance(pin) == inst_
        && !network_->direction(pin)->isAnyOutput();
      std::string target = relative(pin);
      if (!target.empty() && !is_input_port)
        targets.push_back(target);
    }
    if (isPresent(clk) || targets.empty())
      continue;
    if (clk->waveform().empty()) {
      notes_.push_back("create_generated_clock " + clk->name()
                       + ": it has no master clock; not written");
      continue;
    }
    std::string line = clk->isGenerated()
      ? generatedClockLine(clk, entering, tclList(targets))
      : clockLine(clk->name(), clk, tclList(targets), clk->addToPins());
    if (!clk->comment().empty())
      line += " -comment " + tclWord(clk->comment());
    lines.push_back(line);
    inside.push_back(clk);
  }
  // Not before: a clock that enters through a port is not one of these.
  present_.insert(present_.end(), inside.begin(), inside.end());
  return lines;
}

// A generated clock inside the instance. A source outside becomes the port
// through which its clock enters. With no such port the source does not reach
// the instance, and the clock is defined on its own.
std::string
WriteInstanceSdc::generatedClockLine(const Clock *clk,
                                     const ClockPorts &entering,
                                     const std::string &targets)
{
  const Pin *src_pin = clk->srcPin();
  std::string source = relative(src_pin);
  const Clock *master = clk->masterClkInfered() ? nullptr : clk->masterClk();
  if (source.empty()) {
    for (const auto &[port_clk, clk_ports] : entering) {
      if (port_clk == clk->masterClk() || port_clk->pins().contains(src_pin)) {
        const InstancePort *port = clk_ports[0];
        source = getObject("get_ports", port->name);
        // The master can no longer be inferred when the port has two clocks.
        if (port->entering_clocks.size() > 1)
          master = clk->masterClk();
      }
    }
  }
  if (source.empty()) {
    notes_.push_back("create_generated_clock " + clk->name() + ": its source does"
                     " not enter the instance; written as create_clock");
    return clockLine(clk->name(), clk, targets, clk->addToPins());
  }
  std::string line = "create_generated_clock -name " + tclWord(clk->name());
  if (clk->addToPins())
    line += " -add";
  line += " -source " + tclList({source});
  if (master)
    line += " -master_clock " + tclList({getObject("get_clocks", master->name())});
  return line + generatedClockOptions(clk) + " " + targets;
}

// The options of a generated clock that say how it follows its source.
std::string
WriteInstanceSdc::generatedClockOptions(const Clock *clk) const
{
  std::string options;
  if (clk->combinational())
    options += " -combinational";
  if (clk->divideBy() != 0)
    options += sta::format(" -divide_by {}", clk->divideBy());
  if (clk->multiplyBy() != 0)
    options += sta::format(" -multiply_by {}", clk->multiplyBy());
  if (clk->dutyCycle() != 0.0)
    options += sta::format(" -duty_cycle {:.4f}", clk->dutyCycle());
  if (clk->invert())
    options += " -invert";
  if (!clk->edges().empty()) {
    StringSeq edges;
    for (int edge : clk->edges())
      edges.push_back(std::to_string(edge));
    options += " -edges {" + join(edges) + "}";
    if (!clk->edgeShifts().empty()) {
      StringSeq shifts;
      for (float shift : clk->edgeShifts())
        shifts.push_back(timeText(scaled(shift)));
      options += " -edge_shift {" + join(shifts) + "}";
    }
  }
  return options;
}

// Each clock that launches a path to an output gets a virtual capture clock
// with its waveform. The output delays use it, and the paths from every other
// clock to it are false, so each launch clock sees only its own required time.
StringSeq
WriteInstanceSdc::captureClockLines(const ConstClockSeq &captures,
                                    StringSeq &false_path_lines) const
{
  StringSeq lines;
  for (const Clock *clk : captures) {
    std::string capture = captureClockName(clk);
    lines.push_back(clockLine(capture, clk, "", false));
    StringSeq others;
    for (const Clock *other : present_) {
      if (other != clk)
        others.push_back(getObject("get_clocks", other->name()));
    }
    if (!others.empty())
      false_path_lines.push_back("set_false_path -from " + tclList(others)
                                 + " -to " + getObject("get_clocks", capture));
  }
  return lines;
}

// set_clock_groups, for the clocks this SDC has. A capture clock goes with its
// clock. A command is written when at least two of its groups keep a clock,
// or when it has one group and that group keeps one.
StringSeq
WriteInstanceSdc::groupLines(const ConstClockSeq &captures) const
{
  StringSeq lines;
  for (const auto &[name, clk_groups] : sdc_->clockGroups()) {
    std::string line = "set_clock_groups -name " + tclWord(name);
    if (clk_groups->logicallyExclusive())
      line += " -logically_exclusive";
    else if (clk_groups->physicallyExclusive())
      line += " -physically_exclusive";
    else if (clk_groups->asynchronous())
      line += " -asynchronous";
    if (clk_groups->allowPaths())
      line += " -allow_paths";
    // Smallest group first, then by the names of its clocks, as write_sdc.
    std::vector<std::tuple<size_t, StringSeq, ClockSeq>> groups;
    for (ClockGroup *clk_group : *clk_groups->groups()) {
      ClockSeq clks = sortByName(clk_group);
      StringSeq names;
      for (const Clock *clk : clks)
        names.push_back(clk->name());
      groups.push_back({clks.size(), names, clks});
    }
    std::sort(groups.begin(), groups.end());
    size_t kept_groups = 0;
    for (const auto &[size, names, clks] : groups) {
      StringSeq kept;
      for (const Clock *clk : clks) {
        if (isPresent(clk)) {
          kept.push_back(getObject("get_clocks", clk->name()));
          if (std::find(captures.begin(), captures.end(), clk) != captures.end())
            kept.push_back(getObject("get_clocks", captureClockName(clk)));
        }
      }
      if (!kept.empty()) {
        line += " -group " + tclList(kept);
        kept_groups++;
      }
    }
    if (!clk_groups->comment().empty())
      line += " -comment " + tclWord(clk_groups->comment());
    if (kept_groups > 0 && kept_groups >= std::min<size_t>(2, groups.size()))
      lines.push_back(line);
  }
  return lines;
}

////////////////////////////////////////////////////////////////
//
// Input and output delays
//
////////////////////////////////////////////////////////////////

// Input delays of one input port: the arrival at the drivers of its net after
// each clock edge that launches a path to it, the earliest and the latest
// over the drivers. An input delay with no clock arrives on the default
// arrival clock, and its row has no clock either.
std::vector<WriteInstanceSdc::DelayRow>
WriteInstanceSdc::inputRows(const InstancePort &port) const
{
  std::vector<DelaysWrtClks> driver_arrivals;
  for (const Pin *driver : port.drivers) {
    Vertex *vertex = graph_->pinDrvrVertex(driver);
    if (vertex)
      driver_arrivals.push_back(search_->arrivalsWrtClks(vertex, scene_));
  }
  std::vector<std::pair<const Clock*, const ClockEdge*>> clk_edges{
    {nullptr, sdc_->defaultArrivalClockEdge()}};
  for (const Clock *clk : sdc_->clocks()) {
    for (const RiseFall *clk_rf : RiseFall::range())
      clk_edges.push_back({clk, clk->edge(clk_rf)});
  }

  std::vector<DelayRow> rows;
  for (const auto &[clk, clk_edge] : clk_edges) {
    for (const RiseFall *rf : RiseFall::range()) {
      DelayRow row{clk, clk_edge->transition() == RiseFall::fall(), rf, {}, {}};
      for (DelaysWrtClks &arrivals : driver_arrivals) {
        auto found = arrivals.find(clk_edge);
        if (found == arrivals.end())
          continue;
        for (const MinMax *min_max : MinMax::range()) {
          Delay arrival;
          bool exists;
          found->second.value(rf, min_max, arrival, exists);
          if (exists) {
            double time = scaled(delayAsFloat(arrival, min_max, this)
                                 - clk_edge->time());
            if (min_max == MinMax::min())
              keepMin(row.early, time);
            else
              keepMax(row.late, time);
          }
        }
      }
      if (row.early || row.late)
        rows.push_back(row);
    }
  }
  return rows;
}

// Per launching clock, clock edge and data transition, the tightest hold and
// setup required time of the paths that leave the instance through a port.
// They are read at the loads outside the instance and brought back to the
// driver by the wire delay: the required time at the driver itself also holds
// the paths to loads inside the instance. A report of required times keeps
// the loosest instead, which hides every path but the most relaxed one when
// the paths through a pin carry different exceptions.
WriteInstanceSdc::Requireds
WriteInstanceSdc::tightestRequireds(const InstancePort &port) const
{
  // Latest arrival for setup and earliest for hold, by clock edge and
  // transition.
  using PathKey = std::tuple<const ClockEdge*, const RiseFall*, const MinMax*>;
  auto worst_arrivals = [&] (Vertex *vertex) {
    std::map<PathKey, double> arrivals;
    VertexPathIterator path_iter(vertex, scene_, nullptr, nullptr, this);
    while (path_iter.hasNext()) {
      Path *path = path_iter.next();
      const MinMax *min_max = path->minMax(this);
      double arrival = scaled(delayAsFloat(path->arrival(), min_max, this));
      auto [found, is_new] = arrivals.try_emplace({path->clkEdge(this),
                                                   path->transition(this), min_max},
                                                  arrival);
      if (!is_new)
        found->second = min_max == MinMax::max() ? std::max(found->second, arrival)
          : std::min(found->second, arrival);
    }
    return arrivals;
  };

  Requireds requireds;
  Vertex *driver_vertex = graph_->pinDrvrVertex(port.driver);
  if (driver_vertex == nullptr)
    return requireds;
  std::map<PathKey, double> driver_arrivals = worst_arrivals(driver_vertex);
  PinConnectedPinIterator *pin_iter = network_->connectedPinIterator(port.pin);
  while (pin_iter->hasNext()) {
    const Pin *load = pin_iter->next();
    Vertex *load_vertex = network_->isLoad(load) && !network_->isInside(load, inst_)
      ? graph_->pinLoadVertex(load) : nullptr;
    if (load_vertex == nullptr)
      continue;
    std::map<PathKey, double> load_arrivals = worst_arrivals(load_vertex);
    VertexPathIterator path_iter(load_vertex, scene_, nullptr, nullptr, this);
    while (path_iter.hasNext()) {
      Path *path = path_iter.next();
      const ClockEdge *clk_edge = path->clkEdge(this);
      if (clk_edge == nullptr || delayInf(path->required(), this))
        continue;
      const MinMax *min_max = path->minMax(this);
      PathKey key{clk_edge, path->transition(this), min_max};
      auto driver_arrival = driver_arrivals.find(key);
      double wire_delay = driver_arrival == driver_arrivals.end() ? 0.0
        : load_arrivals[key] - driver_arrival->second;
      double required = scaled(delayAsFloat(path->required(), min_max, this))
        - wire_delay;
      Required &tightest = requireds[{clk_edge->clock(), clk_edge->transition(),
                                      path->transition(this)}];
      if (min_max == MinMax::min())
        keepMax(tightest.hold, required);
      else
        keepMin(tightest.setup, required);
    }
  }
  delete pin_iter;
  return requireds;
}

// Output delays of one output port, so the required time at the port is the
// one it has in the design.
//
// A required time is known per launching clock edge, while an output delay is
// relative to the capturing edge, so the capture edge is worked out first.
// The logic behind the port is the same for both launch edges. When the
// fall-launched required time is about a period later than the rise-launched
// one the capture is on the fall edge, otherwise on the rise edge. Setup and
// hold are captured on their own edges.
std::vector<WriteInstanceSdc::DelayRow>
WriteInstanceSdc::outputRows(const InstancePort &port) const
{
  Requireds requireds = tightestRequireds(port);
  std::vector<DelayRow> rows;
  for (const Clock *clk : sdc_->clocks()) {
    double rise_edge = scaled(clk->edge(RiseFall::rise())->time());
    double fall_edge = scaled(clk->edge(RiseFall::fall())->time());
    double period = scaled(clk->period());
    for (const RiseFall *rf : RiseFall::range()) {
      Required rise = requireds[{clk, RiseFall::rise(), rf}];
      Required fall = requireds[{clk, RiseFall::fall(), rf}];
      // Setup and hold each find their own capture edge. Rise launch captured
      // at the fall edge has fall launch captured a period later.
      bool setup_fall = rise.setup && fall.setup
        && *fall.setup - *rise.setup > period / 2;
      bool hold_fall = rise.hold && fall.hold
        && *fall.hold - *rise.hold > period / 2;
      OptTime late, early;
      if (setup_fall)
        late = std::max(fall_edge - *rise.setup, fall_edge + period - *fall.setup);
      if (hold_fall)
        early = std::min(fall_edge - period - *rise.hold, fall_edge - *fall.hold);
      for (const Required &required : {rise, fall}) {
        if (required.setup && !setup_fall)
          keepMax(late, rise_edge + period - *required.setup);
        if (required.hold && !hold_fall)
          keepMin(early, rise_edge - *required.hold);
      }
      if (late && early && setup_fall == hold_fall)
        rows.push_back({clk, setup_fall, rf, early, late});
      else {
        if (late)
          rows.push_back({clk, setup_fall, rf, {}, late});
        if (early)
          rows.push_back({clk, hold_fall, rf, early, {}});
      }
    }
  }
  return rows;
}

// The set_input_delay and set_output_delay lines of the instance. launches
// are the clocks the input delays name, captures the clocks whose launches
// the output delays stand for, each written against its capture clock.
StringSeq
WriteInstanceSdc::delayLines(ConstClockSeq &launches,
                             ConstClockSeq &captures) const
{
  StringSeq lines;
  for (const InstancePort &port : ports_) {
    // A port a clock travels through, in or out, carries no data delay.
    if (port.driver == nullptr || !port.clocks.empty())
      continue;
    if (port.is_input) {
      for (const DelayRow &row : inputRows(port))
        addDelayLines(port, row, true, lines, launches);
    }
    if (port.is_output) {
      for (const DelayRow &row : outputRows(port))
        addDelayLines(port, row, false, lines, captures);
    }
  }
  return lines;
}

// The -max and -min lines of one delay, after the options. clks takes the
// clock of a delay that is written.
void
WriteInstanceSdc::addDelayLines(const InstancePort &port,
                                DelayRow row,
                                bool is_input,
                                StringSeq &lines,
                                ConstClockSeq &clks) const
{
  if (options_.setup_only)
    row.early.reset();
  const std::optional<float> &fraction = is_input ? options_.input_fraction
    : options_.output_fraction;
  // An arrival with no clock has no period to take a share of.
  if (row.late && fraction && row.clk)
    row.late = *fraction * scaled(row.clk->period());
  float derate = is_input ? options_.input_derate : options_.output_derate;
  if (row.late)
    *row.late *= derate;
  if (row.early)
    *row.early *= derate;
  if (!(row.late || row.early))
    return;
  std::string options;
  if (row.clk) {
    std::string clock = is_input ? row.clk->name() : captureClockName(row.clk);
    options = " -clock " + getObject("get_clocks", clock)
      + (row.clk_fall ? " -clock_fall" : "");
    addUnique(clks, row.clk);
  }
  options += row.rf == RiseFall::rise() ? " -rise" : " -fall";
  std::string target = " -add_delay " + getObject("get_ports", port.name);
  std::string cmd = is_input ? "set_input_delay " : "set_output_delay ";
  if (row.late)
    lines.push_back(cmd + timeText(*row.late) + options + " -max" + target);
  if (row.early)
    lines.push_back(cmd + timeText(*row.early) + options + " -min" + target);
}

} // namespace sta
