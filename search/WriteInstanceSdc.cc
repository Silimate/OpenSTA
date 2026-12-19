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
#include <array>
#include <filesystem>
#include <fstream>
#include <map>
#include <tuple>
#include <unordered_map>
#include <unordered_set>
#include <vector>

#include "Clock.hh"
#include "ClockGroups.hh"
#include "ContainerHelpers.hh"
#include "ExceptionPath.hh"
#include "Format.hh"
#include "Graph.hh"
#include "GraphDelayCalc.hh"
#include "Liberty.hh"
#include "Mode.hh"
#include "Network.hh"
#include "NetworkCmp.hh"
#include "Path.hh"
#include "PortDirection.hh"
#include "Report.hh"
#include "Scene.hh"
#include "Sdc.hh"
#include "Search.hh"
#include "search/Sim.hh"
#include "Sta.hh"
#include "StringUtil.hh"
#include "TimingRole.hh"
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

static std::string_view
transitionPrefix(const RiseFallBoth *rf)
{
  if (rf == RiseFallBoth::rise())
    return "-rise_";
  else if (rf == RiseFallBoth::fall())
    return "-fall_";
  else
    return "-";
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

// The text of the values of a command, by RiseFall::index() and
// MinMax::index().
using RiseFallMinMaxText
  = std::array<std::array<std::string, MinMax::index_count>, RiseFall::index_count>;

// The lines of a command with a value per rise and fall, min and max, as few
// as say the same: equal values share a line, and a value the command starts
// from needs none.
static void
addRiseFallMinMaxLines(std::string_view cmd,
                       const RiseFallMinMaxText &values,
                       std::string_view default_value,
                       const std::string &target,
                       StringSeq &lines)
{
  auto add = [&] (const std::string &value, std::string_view flags) {
    if (value != default_value)
      lines.push_back(sta::format("{} {}{} {}", cmd, value, flags, target));
  };
  size_t min = MinMax::minIndex(), max = MinMax::maxIndex();
  auto add_min_max = [&] (const auto &min_max, const std::string &flags) {
    if (min_max[min] == min_max[max])
      add(min_max[min], flags);
    else {
      add(min_max[min], flags + " -min");
      add(min_max[max], flags + " -max");
    }
  };
  const auto &rise = values[RiseFall::riseIndex()];
  const auto &fall = values[RiseFall::fallIndex()];
  if (rise == fall)
    add_min_max(rise, "");
  else {
    add_min_max(rise, " -rise");
    add_min_max(fall, " -fall");
  }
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
    size_t exception_count;
  };
  // A hierarchical pin that can stand for leaf pins in a -through: every
  // load it has on its net is listed there.
  struct HierPin
  {
    const Pin *pin;
    const Instance *inst;
    size_t load_count;
  };
  // One net that listed -through pins are on.
  struct ThruNet
  {
    size_t listed_loads = 0;
    // Listed loads at or below each instance.
    std::unordered_map<const Instance*, size_t> listed_in;
    // By instance, its input pin on the net: stands for the loads inside.
    std::unordered_map<const Instance*, HierPin> input_pins;
    // Output pins on the net, most loads first: stand for the loads outside.
    std::vector<HierPin> output_pins;
  };
  // A -through as timing sees it, found once for all instances.
  struct Thru
  {
    // The hierarchical pins the list names, each with the loads it stands for.
    std::vector<std::pair<const Pin*, PinSeq>> named_hier_pins;
    // The leaf pins and top level ports the list names itself.
    std::unordered_set<const Pin*> named_leaf_pins;
    // The leaf pins and top level ports the pin list stands for.
    PinSeq pins;
    std::unordered_map<const Pin*, size_t> pin_net;
    std::vector<ThruNet> nets;
    // The listed pins at or below each instance.
    std::unordered_map<const Instance*, PinSeq> pins_in;
    // For each listed net, by instance, its pins on the net.
    std::vector<std::unordered_map<const Instance*, PinSeq>> net_pins;
  };
  struct ThruObjects
  {
    StringSeq objects;
    // The list named something outside the instance.
    bool had_outside = false;
    // Leaf pins written by their own names, which synthesis gives.
    int leaf_pins = 0;
  };
  using ClockPorts = std::vector<std::pair<const Clock*,
                                           std::vector<const InstancePort*>>>;
  // By launching clock, clock edge and data transition.
  using Requireds = std::map<std::tuple<const Clock*, const RiseFall*, const RiseFall*>,
                             Required>;
  using PinUSet = std::unordered_set<const Pin*>;
  // By port driver, whether the start points of the logic in front of it are
  // named by a -from: start_hit when some is, start_miss when some is not.
  using StartFlags = std::unordered_map<const Pin*, unsigned char>;
  static constexpr unsigned char start_hit = 1;
  static constexpr unsigned char start_miss = 2;

  void collectInstances(const Instance *parent,
                        InstanceSeq &instances) const;
  InstanceSdc instanceSdc(const Instance *inst);
  void findPorts();
  PinSeq netDrivers(const Pin *pin) const;
  std::string relativeName(std::string_view path_name) const;
  std::string relative(const Pin *pin) const;
  std::string relative(const Instance *inst) const;
  std::string relative(const Net *net) const;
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
                       ConstClockSeq &captures,
                       StringSeq &slew_load_lines) const;
  double portSlew(const Pin *driver,
                  const RiseFall *rf,
                  double slew) const;
  void addInputSlewLines(const InstancePort &port,
                         StringSeq &lines) const;
  void addOutputLoadLines(const InstancePort &port,
                          PinUSet &loaded_drivers,
                          StringSeq &lines) const;
  void addDelayLines(const InstancePort &port,
                     DelayRow row,
                     bool is_input,
                     StringSeq &lines,
                     ConstClockSeq &clks) const;

  StringSeq exceptionLines();
  bool exceptionLine(ExceptionPath *exception,
                     std::string &line,
                     StringSeq &notes);
  StringSeq exceptionHead(const ExceptionPath *exception) const;
  StringSeq exceptionTail(ExceptionPath *exception) const;
  void splitObjects(ExceptionFromTo *from_to,
                    StringSeq &inside,
                    PinUSet &outside_pins) const;
  void rewriteFrom(ExceptionFrom *from,
                   StringSeq &objects,
                   StringSeq &partial_ports);
  const StartFlags &fromStartFlags(ExceptionFrom *from);
  void findLevelVertices();
  std::vector<unsigned char> propagateStartFlags(const PinSet &from_pins) const;
  bool searchVertex(const Vertex *vertex) const;
  bool searchThru(Edge *edge) const;
  ThruObjects rewriteThru(ExceptionThru *exception_thru);
  void thruNetsAndInstances(ExceptionThru *exception_thru,
                            const Thru &thru,
                            ThruObjects &result) const;
  const Thru &findThru(ExceptionThru *exception_thru);
  void findThruNet(const Pin *pin,
                   const PinUSet &listed,
                   Thru &thru) const;
  const HierPin *insideHierPin(const ThruNet &net,
                               const Pin *pin) const;
  const HierPin *outputHierPin(const ThruNet &net) const;

  // The call.
  WriteInstanceSdcOptions options_;
  const Scene *scene_;
  const Mode *mode_;
  const Sdc *sdc_;
  double time_scale_;
  InstanceSeq insts_;
  // False path, multicycle and path delay exceptions, as write_sdc orders them.
  ExceptionPathSeq exceptions_;

  // What the exceptions need of the design, found once for all instances.
  PinUSet boundary_drivers_;
  std::vector<Vertex*> level_vertices_;
  VertexId max_vertex_id_;
  std::unordered_map<ExceptionFrom*, StartFlags> from_start_flags_;
  std::unordered_map<ExceptionThru*, Thru> thrus_;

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
  max_vertex_id_(0),
  inst_(nullptr)
{
  for (ExceptionPath *exception : sdc_->exceptions()) {
    // A loop breaking exception is a false path made by the timer, not a
    // constraint.
    if ((exception->isFalse() || exception->isMultiCycle() || exception->isPathDelay())
        && !exception->isLoop() && !exception->isFilter())
      exceptions_.push_back(exception);
  }
  sort(exceptions_, ExceptionPathLess(network_));
}

void
WriteInstanceSdc::write(const std::string &dir,
                        const InstanceSeq &instances)
{
  insts_ = instances;
  if (insts_.empty())
    collectInstances(network_->topInstance(), insts_);

  std::filesystem::create_directories(dir);
  StringSeq index_lines;
  std::string report;
  for (const Instance *inst : insts_) {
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

    report += sta::format("{} (module {}): clocks {{{}}}, {} boundary delays,"
                          " {} exceptions\n",
                          instance.path, instance.module, join(instance.clocks),
                          instance.delay_count, instance.exception_count);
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
  StringSeq slew_load_lines;
  StringSeq delay_lines = delayLines(launches, captures, slew_load_lines);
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
  StringSeq exception_lines = exceptionLines();

  InstanceSdc result;
  result.path = path_;
  result.module = network_->cellName(inst);
  result.notes = notes_;
  result.delay_count = delay_lines.size();
  result.exception_count = exception_lines.size();
  for (const Clock *clk : present_)
    result.clocks.push_back(clk->name());
  result.sdc = sta::format("# Generated by write_instance_sdc\n"
                           "# Instance: {} (module {})\n",
                           path_, result.module);
  if (!options_.comment.empty())
    result.sdc += "# " + options_.comment + "\n";
  // Loads are written in fF whatever the unit of the library, which can be
  // one set_units has no name for, such as 10fF.
  result.sdc += "set_units -time " + units_->timeUnit()->scaleAbbrevSuffix()
    + " -capacitance fF\n";
  for (const StringSeq &lines : {clock_lines, capture_lines, inside_lines,
                                 groupLines(captures), delay_lines,
                                 slew_load_lines,
                                 capture_false_paths, exception_lines}) {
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
    const PortDirection *dir = network_->direction(pin);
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

std::string
WriteInstanceSdc::relative(const Instance *inst) const
{
  if (inst != inst_ && network_->isInside(inst, inst_))
    return getObject("get_cells", relativeName(sdc_network_->pathName(inst)));
  else
    return "";
}

std::string
WriteInstanceSdc::relative(const Net *net) const
{
  if (network_->isInside(net, inst_))
    return getObject("get_nets", relativeName(sdc_network_->pathName(net)));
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
      if (clk_edge == nullptr || delayIsInf(path->required(), this))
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
// slew_load_lines takes the slew at each input and the load outside each
// output, read at the same ports.
StringSeq
WriteInstanceSdc::delayLines(ConstClockSeq &launches,
                             ConstClockSeq &captures,
                             StringSeq &slew_load_lines) const
{
  StringSeq lines;
  PinUSet loaded_drivers;
  for (const InstancePort &port : ports_) {
    if (port.driver == nullptr)
      continue;
    if (port.is_input)
      addInputSlewLines(port, slew_load_lines);
    if (port.is_output)
      addOutputLoadLines(port, loaded_drivers, slew_load_lines);
    // A port a clock travels through, in or out, carries no data delay.
    if (!port.clocks.empty())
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

// The slew of a driver as a port has to state it. A slew is the time between
// two thresholds of its library, and the slew on a port is read with the
// thresholds of the first library read, so it is converted to those.
double
WriteInstanceSdc::portSlew(const Pin *driver,
                           const RiseFall *rf,
                           double slew) const
{
  auto threshold_span = [&] (const LibertyLibrary *library) {
    return (library->slewUpperThreshold(rf) - library->slewLowerThreshold(rf))
      / library->slewDerateFromLibrary();
  };
  const LibertyLibrary *port_library = network_->defaultLibertyLibrary();
  // A top level port is itself in the first library's thresholds.
  const LibertyPort *liberty_port = network_->isTopLevelPort(driver) ? nullptr
    : network_->libertyPort(driver);
  if (liberty_port == nullptr || port_library == nullptr)
    return slew;
  const LibertyLibrary *driver_library = liberty_port->libertyCell()->libertyLibrary();
  return slew * threshold_span(port_library) / threshold_span(driver_library);
}

// The slew at the drivers of an input's net outside the instance, the
// smallest and the largest over them, so the cells behind the port are driven
// as in the design.
void
WriteInstanceSdc::addInputSlewLines(const InstancePort &port,
                                    StringSeq &lines) const
{
  RiseFallMinMaxText slews;
  for (const RiseFall *rf : RiseFall::range()) {
    for (const MinMax *min_max : MinMax::range()) {
      DcalcAPIndex ap_index = scene_->dcalcAnalysisPtIndex(min_max);
      OptTime slew;
      for (const Pin *driver : port.drivers) {
        Vertex *vertex = graph_->pinDrvrVertex(driver);
        if (vertex == nullptr || network_->isInside(driver, inst_))
          continue;
        double driver_slew = portSlew(driver, rf,
                                      scaled(delayAsFloat(graph_->slew(vertex, rf,
                                                                       ap_index))));
        if (min_max == MinMax::min())
          keepMin(slew, driver_slew);
        else
          keepMax(slew, driver_slew);
      }
      if (!slew)
        return;
      slews[rf->index()][min_max->index()] = timeText(*slew);
    }
  }
  addRiseFallMinMaxLines("set_input_transition", slews, timeText(0.0),
                         getObject("get_ports", port.name), lines);
}

// The capacitance a driver inside the instance sees on an output's net in
// the design, less the pins of the instance on the net, which timing the
// instance alone adds back. loaded_drivers are the drivers that have their
// load: two ports on one net share it.
void
WriteInstanceSdc::addOutputLoadLines(const InstancePort &port,
                                     PinUSet &loaded_drivers,
                                     StringSeq &lines) const
{
  auto inside = std::find_if(port.drivers.begin(), port.drivers.end(),
                             [&] (const Pin *driver) {
                               return network_->isInside(driver, inst_);
                             });
  if (inside == port.drivers.end() || !loaded_drivers.insert(*inside).second)
    return;
  PinSeq inside_pins;
  PinConnectedPinIterator *pin_iter = network_->connectedPinIterator(port.pin);
  while (pin_iter->hasNext()) {
    const Pin *pin = pin_iter->next();
    if (network_->isInside(pin, inst_))
      inside_pins.push_back(pin);
  }
  delete pin_iter;

  auto cap_text = [] (double cap) { return sta::format("{:.6f}", cap / 1e-15); };
  RiseFallMinMaxText loads;
  for (const RiseFall *rf : RiseFall::range()) {
    for (const MinMax *min_max : MinMax::range()) {
      float pin_cap, wire_cap;
      graph_delay_calc_->loadCap(*inside, rf, scene_, min_max, pin_cap, wire_cap);
      float inside_cap = 0.0;
      for (const Pin *pin : inside_pins)
        inside_cap += sdc_->pinCapacitance(pin, rf, scene_, min_max);
      loads[rf->index()][min_max->index()]
        = cap_text(std::max(0.0f, pin_cap + wire_cap - inside_cap));
    }
  }
  addRiseFallMinMaxLines("set_load", loads, cap_text(0.0),
                         getObject("get_ports", port.name), lines);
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

////////////////////////////////////////////////////////////////
//
// Exceptions
//
////////////////////////////////////////////////////////////////

StringSeq
WriteInstanceSdc::exceptionLines()
{
  StringSeq lines;
  for (ExceptionPath *exception : exceptions_) {
    std::string line;
    StringSeq notes;
    // Notes are kept only for an exception that reaches the instance.
    if (exceptionLine(exception, line, notes)) {
      if (!line.empty())
        lines.push_back(line);
      notes_.insert(notes_.end(), notes.begin(), notes.end());
    }
  }
  return lines;
}

// The command of an exception and its flags.
StringSeq
WriteInstanceSdc::exceptionHead(const ExceptionPath *exception) const
{
  StringSeq words;
  const MinMaxAll *min_max = exception->minMax();
  if (exception->isPathDelay()) {
    words.emplace_back(min_max == MinMaxAll::max() ? "set_max_delay" : "set_min_delay");
    if (exception->ignoreClkLatency())
      words.emplace_back("-ignore_clock_latency");
    if (!exception->breakPath())
      words.emplace_back("-probe");
    return words;
  }
  words.emplace_back(exception->isFalse() ? "set_false_path" : "set_multicycle_path");
  if (min_max == MinMaxAll::min())
    words.emplace_back("-hold");
  else if (min_max == MinMaxAll::max())
    words.emplace_back("-setup");
  if (exception->isMultiCycle()) {
    // A hold multicycle counts from the start clock unless told otherwise, a
    // setup one from the end clock.
    if (min_max == MinMaxAll::min()) {
      if (exception->useEndClk())
        words.emplace_back("-end");
    }
    else if (!exception->useEndClk())
      words.emplace_back("-start");
  }
  return words;
}

// One exception for the instance. It is written when every -from, -through
// and -to still names something in the instance, and line is empty otherwise.
// Returns whether the exception reaches the instance through some clause. An
// exception with no clause at all does not: it applies to no path.
bool
WriteInstanceSdc::exceptionLine(ExceptionPath *exception,
                                std::string &line,
                                StringSeq &notes)
{
  StringSeq words = exceptionHead(exception);
  const std::string cmd = words[0];
  bool keep = true;
  bool touches = false;
  auto add_clause = [&] (const RiseFallBoth *rf,
                         std::string_view key,
                         const StringSeq &objects) {
    keep &= !objects.empty();
    if (!objects.empty()) {
      touches = true;
      words.push_back(std::string(transitionPrefix(rf)) + std::string(key));
      words.push_back(tclList(objects));
    }
  };

  if (exception->from()) {
    StringSeq objects, partial_ports;
    rewriteFrom(exception->from(), objects, partial_ports);
    if (!partial_ports.empty()) {
      touches = true;
      notes.push_back(cmd + ": -from covers only part of the logic in front of "
                      + join(partial_ports, ", ") + "; left off there, so the paths"
                      " it covers are timed without it");
    }
    add_clause(exception->from()->transition(), "from", objects);
  }
  if (exception->thrus()) {
    for (ExceptionThru *thru : *exception->thrus()) {
      ThruObjects rewritten = rewriteThru(thru);
      if (rewritten.had_outside && rewritten.objects.empty())
        notes.push_back(cmd + ": -through is outside; not written");
      else if (rewritten.had_outside)
        notes.push_back(cmd + ": -through names objects outside; they are left out");
      else if (rewritten.leaf_pins > 0)
        notes.push_back(sta::format("{}: -through names {} pin(s) of cells that"
                                    " synthesis names; they may not exist when the"
                                    " instance is synthesized alone",
                                    cmd, rewritten.leaf_pins));
      add_clause(thru->transition(), "through", rewritten.objects);
    }
  }
  ExceptionTo *to = exception->to();
  if (to && to->hasObjects()) {
    // Only the objects inside the instance are kept.
    StringSeq objects;
    PinUSet outside_pins;
    splitObjects(to, objects, outside_pins);
    if (!outside_pins.empty() && objects.empty())
      notes.push_back(cmd + ": -to is outside; not written. The output delays hold"
                      " the tightest required time behind each port");
    add_clause(to->transition(), "to", objects);
  }
  else if (!exception->isFalse() && !present_.empty()) {
    // Without -to it would also reach the paths that leave through an output,
    // whose output delay already holds it: end it at the clocks of the
    // instance's own registers. A false path has no required time for an
    // output delay to hold.
    StringSeq clocks;
    for (const Clock *clk : present_)
      clocks.push_back(getObject("get_clocks", clk->name()));
    words.insert(words.end(), {"-to", tclList(clocks)});
  }
  StringSeq tail = exceptionTail(exception);
  words.insert(words.end(), tail.begin(), tail.end());

  if (keep && touches)
    line = join(words);
  return touches;
}

// What follows the clauses of an exception: the edge at its end point, its
// value and its comment.
StringSeq
WriteInstanceSdc::exceptionTail(ExceptionPath *exception) const
{
  StringSeq words;
  ExceptionTo *to = exception->to();
  if (to && to->endTransition() != RiseFallBoth::riseFall())
    words.emplace_back(to->endTransition() == RiseFallBoth::rise() ? "-rise" : "-fall");
  if (exception->isMultiCycle())
    words.push_back(std::to_string(exception->pathMultiplier()));
  else if (exception->isPathDelay())
    words.push_back(timeText(scaled(exception->delay())));
  if (!exception->comment().empty())
    words.insert(words.end(), {"-comment", tclWord(exception->comment())});
  return words;
}

// Split the objects of a -from or -to at the instance boundary: the SDC
// expressions of those inside it and of the clocks its SDC has, and the pins
// outside it, an instance outside standing for its pins.
void
WriteInstanceSdc::splitObjects(ExceptionFromTo *from_to,
                               StringSeq &inside,
                               PinUSet &outside_pins) const
{
  if (from_to->pins()) {
    for (const Pin *pin : sortByPathName(from_to->pins(), sdc_network_)) {
      std::string object = relative(pin);
      if (object.empty())
        outside_pins.insert(pin);
      else
        inside.push_back(object);
    }
  }
  if (from_to->clks()) {
    for (const Clock *clk : sortByName(from_to->clks())) {
      if (isPresent(clk))
        inside.push_back(getObject("get_clocks", clk->name()));
    }
  }
  if (from_to->instances()) {
    for (const Instance *inst : sortByPathName(from_to->instances(), sdc_network_)) {
      std::string object = relative(inst);
      if (object.empty()) {
        InstancePinIterator *pin_iter = network_->pinIterator(inst);
        while (pin_iter->hasNext())
          outside_pins.insert(pin_iter->next());
        delete pin_iter;
      }
      else
        inside.push_back(object);
    }
  }
}

// Rewrite a -from for the instance. An input port stands for the objects
// outside when every start point of the logic in front of it is named by the
// -from. partial_ports are the ports left off because only some are, or
// because the -from is for one edge, which at a register clock pin is the
// clock's and at a port would be the data's.
void
WriteInstanceSdc::rewriteFrom(ExceptionFrom *from,
                              StringSeq &objects,
                              StringSeq &partial_ports)
{
  PinUSet outside_pins;
  splitObjects(from, objects, outside_pins);
  if (outside_pins.empty())
    return;
  const StartFlags &start_flags = fromStartFlags(from);
  bool one_edge = from->transition() != RiseFallBoth::riseFall();
  for (const InstancePort &port : ports_) {
    unsigned char flags = 0;
    for (const Pin *driver : port.drivers) {
      // Only the drivers with a named start point are kept.
      auto found = start_flags.find(driver);
      flags |= found == start_flags.end() ? start_miss : found->second;
    }
    if (!port.is_input || !(flags & start_hit))
      continue;
    if (flags == start_hit && !one_edge)
      objects.push_back(getObject("get_ports", port.name));
    else
      partial_ports.push_back(port.name);
  }
}

// The drivers of the ports of the instances being written, and every vertex
// in level order, for propagateStartFlags.
void
WriteInstanceSdc::findLevelVertices()
{
  for (const Instance *inst : insts_) {
    InstancePinIterator *pin_iter = network_->pinIterator(inst);
    while (pin_iter->hasNext()) {
      for (const Pin *driver : netDrivers(pin_iter->next()))
        boundary_drivers_.insert(driver);
    }
    delete pin_iter;
  }
  VertexIterator vertex_iter(graph_);
  while (vertex_iter.hasNext()) {
    Vertex *vertex = vertex_iter.next();
    level_vertices_.push_back(vertex);
    // Vertex ids have gaps after netlist edits.
    max_vertex_id_ = std::max(max_vertex_id_, graph_->id(vertex));
  }
  std::stable_sort(level_vertices_.begin(), level_vertices_.end(),
                   [] (const Vertex *vertex1, const Vertex *vertex2) {
                     return vertex1->level() < vertex2->level();
                   });
}

// For every vertex, by id, whether the start points of the logic in front of
// it are named by a -from: start_hit when some is, start_miss when some is
// not. One pass in level order instead of a fan-in search for each port: a
// start point (a register clock pin, the start of a path delay, or a pin with
// nothing in front of it) is named or not, and any other pin takes what the
// pins in front of it have. The arcs are those a fan-in search for start
// points goes through.
std::vector<unsigned char>
WriteInstanceSdc::propagateStartFlags(const PinSet &from_pins) const
{
  std::vector<unsigned char> flags(max_vertex_id_ + 1, 0);
  // An arc that goes back to an earlier level is part of a loop, and what
  // comes around it needs another pass.
  bool has_loop = false;
  bool changed = true;
  while (changed) {
    changed = false;
    for (Vertex *vertex : level_vertices_) {
      const Pin *pin = vertex->pin();
      unsigned char vertex_flags = 0;
      bool has_fanin = false;
      bool is_start = network_->isRegClkPin(pin)
        || (sdc_->isPathDelayInternalFromBreak(pin) && !sdc_->isLeafPinClock(pin));
      if (!is_start && searchVertex(vertex)) {
        VertexInEdgeIterator edge_iter(vertex, graph_);
        while (edge_iter.hasNext()) {
          Edge *edge = edge_iter.next();
          Vertex *from_vertex = edge->from(graph_);
          if (searchThru(edge) && searchVertex(from_vertex)) {
            has_fanin = true;
            has_loop |= from_vertex->level() >= vertex->level();
            vertex_flags |= flags[graph_->id(from_vertex)];
          }
          else if (edge->role() == TimingRole::latchDtoQ()
                   && from_pins.contains(from_vertex->pin()))
            // A latch data pin starts paths too, and a fan-in search does not
            // go to it: the port is never all of the -from.
            vertex_flags |= start_hit | start_miss;
        }
      }
      if (!has_fanin)
        vertex_flags |= from_pins.contains(pin) ? start_hit : start_miss;
      unsigned char &kept = flags[graph_->id(vertex)];
      changed |= has_loop && (kept | vertex_flags) != kept;
      kept |= vertex_flags;
    }
  }
  return flags;
}

// For the driver of each port of the instances being written, the start flags
// of a -from. Only the drivers with a named start point are kept.
const WriteInstanceSdc::StartFlags &
WriteInstanceSdc::fromStartFlags(ExceptionFrom *from)
{
  auto found = from_start_flags_.find(from);
  if (found != from_start_flags_.end())
    return found->second;
  if (level_vertices_.empty())
    findLevelVertices();
  std::vector<unsigned char> flags = propagateStartFlags(from->allPins(network_));
  StartFlags &start_flags = from_start_flags_[from];
  for (const Pin *driver : boundary_drivers_) {
    Vertex *driver_vertex = graph_->pinDrvrVertex(driver);
    unsigned char driver_flags = driver_vertex ? flags[graph_->id(driver_vertex)] : 0;
    if (driver_flags & start_hit)
      start_flags[driver] = driver_flags;
  }
  return start_flags;
}

// A fan-in search goes to or from a pin that is not disabled or constant.
bool
WriteInstanceSdc::searchVertex(const Vertex *vertex) const
{
  return !sdc_->isDisabledConstraint(vertex->pin())
    && !mode_->sim()->isConstant(vertex);
}

// A fan-in search for start points goes through these arcs.
bool
WriteInstanceSdc::searchThru(Edge *edge) const
{
  const TimingRole *role = edge->role();
  const Sim *sim = mode_->sim();
  return (role == TimingRole::wire() || role == TimingRole::combinational()
          || role == TimingRole::tristateEnable()
          || role == TimingRole::tristateDisable()
          || role == TimingRole::regClkToQ() || role == TimingRole::latchEnToQ())
    && !sdc_->isDisabledConstraint(edge)
    && !sim->isDisabledCond(edge)
    && !isDisabledCondDefault(edge)
    && !isDisabledBidirectInstPath(edge)
    && sim->simTimingSense(edge) != TimingSense::none;
}

// Rewrite a -through for the instance.
//
// Timing sees a hierarchical pin as the leaf pins it stands for, and synthesis
// names those cells. So a pin of the instance, or of an instance inside it,
// whose loads are all listed is written by its own name, which comes from the
// RTL and exists when the instance is synthesized alone. A net outside is the
// ports it reaches the instance through, and the instance itself is all of
// its ports.
WriteInstanceSdc::ThruObjects
WriteInstanceSdc::rewriteThru(ExceptionThru *exception_thru)
{
  const Thru &thru = findThru(exception_thru);
  ThruObjects result;
  PinUSet written;
  auto write_hier_pin = [&] (const HierPin *hier_pin) {
    if (written.insert(hier_pin->pin).second)
      result.objects.push_back(relative(hier_pin->pin));
  };
  // A named hierarchical pin in the instance is written as it is: it has the
  // name the RTL gives it, and stands for exactly the paths it was named for.
  PinUSet covered;
  std::unordered_map<size_t, size_t> covered_outside;
  size_t unmatched_outside = thru.pins.size();
  for (const auto &[hier_pin, loads] : thru.named_hier_pins) {
    if (network_->isInside(hier_pin, inst_) && written.insert(hier_pin).second) {
      result.objects.push_back(relative(hier_pin));
      for (const Pin *load : loads) {
        // A load the list also names itself is kept: it may be reached from
        // another driver too.
        if (!thru.named_leaf_pins.contains(load) && covered.insert(load).second
            && !network_->isInside(load, inst_)) {
          covered_outside[thru.pin_net.at(load)]++;
          unmatched_outside--;
        }
      }
    }
  }
  auto pins_inside = thru.pins_in.find(inst_);
  if (pins_inside != thru.pins_in.end()) {
    unmatched_outside -= pins_inside->second.size();
    for (const Pin *pin : pins_inside->second) {
      if (covered.contains(pin))
        continue;
      const HierPin *hier_pin = network_->isLoad(pin)
        ? insideHierPin(thru.nets[thru.pin_net.at(pin)], pin)
        : nullptr;
      if (hier_pin)
        write_hier_pin(hier_pin);
      else {
        result.objects.push_back(relative(pin));
        result.leaf_pins++;
      }
    }
  }
  // An output of the instance stands for the listed loads outside it.
  for (size_t i = 0; i < thru.nets.size(); i++) {
    const ThruNet &net = thru.nets[i];
    auto listed_inside = net.listed_in.find(inst_);
    size_t loads_outside = net.listed_loads
      - (listed_inside == net.listed_in.end() ? 0 : listed_inside->second);
    auto already = covered_outside.find(i);
    if (already != covered_outside.end())
      loads_outside -= already->second;
    const HierPin *hier_pin = loads_outside > 0 ? outputHierPin(net) : nullptr;
    if (hier_pin) {
      write_hier_pin(hier_pin);
      unmatched_outside -= loads_outside;
    }
  }
  result.had_outside = unmatched_outside > 0;

  thruNetsAndInstances(exception_thru, thru, result);
  return result;
}

// The nets and instances of a -through. A net outside is the ports it reaches
// the instance through, and the instance itself is all of its ports.
void
WriteInstanceSdc::thruNetsAndInstances(ExceptionThru *exception_thru,
                                       const Thru &thru,
                                       ThruObjects &result) const
{
  if (exception_thru->nets()) {
    NetSeq nets = sortByPathName(exception_thru->nets(), sdc_network_);
    for (size_t i = 0; i < nets.size(); i++) {
      std::string object = relative(nets[i]);
      auto ports = thru.net_pins[i].find(inst_);
      if (!object.empty())
        result.objects.push_back(object);
      else if (ports != thru.net_pins[i].end()) {
        // A net outside reaches the instance through its ports.
        for (const Pin *pin : ports->second)
          result.objects.push_back(relative(pin));
      }
      else
        result.had_outside = true;
    }
  }
  if (exception_thru->instances()) {
    for (const Instance *inst : sortByPathName(exception_thru->instances(),
                                               sdc_network_)) {
      std::string object = relative(inst);
      if (inst == inst_) {
        // Through the instance itself is through one of its ports.
        result.objects.emplace_back("[all_inputs]");
        result.objects.emplace_back("[all_outputs]");
      }
      else if (!object.empty())
        result.objects.push_back(object);
      else
        result.had_outside = true;
    }
  }
}

// The hierarchical pin, of the instance or inside it, that stands for the
// most listed loads with a listed pin inside the instance.
const WriteInstanceSdc::HierPin *
WriteInstanceSdc::insideHierPin(const ThruNet &net,
                                const Pin *pin) const
{
  const HierPin *best = nullptr;
  // The inputs above the pin stand for it, the outermost for the most pins.
  const Instance *pin_inst = network_->instance(pin);
  for (const Instance *inst = pin_inst; ; inst = network_->parent(inst)) {
    auto input_pin = net.input_pins.find(inst);
    if (input_pin != net.input_pins.end())
      best = &input_pin->second;
    if (inst == inst_)
      break;
  }
  // So does an output of an instance the pin is outside of.
  for (const HierPin &output_pin : net.output_pins) {
    if (network_->isInside(output_pin.inst, inst_)
        && !network_->isInside(pin_inst, output_pin.inst)) {
      if (best == nullptr || output_pin.load_count > best->load_count)
        best = &output_pin;
      break;
    }
  }
  return best;
}

// The output of the instance, or inside it, that stands for the most listed
// loads. They include every listed load outside the instance.
const WriteInstanceSdc::HierPin *
WriteInstanceSdc::outputHierPin(const ThruNet &net) const
{
  for (const HierPin &output_pin : net.output_pins) {
    if (network_->isInside(output_pin.inst, inst_))
      return &output_pin;
  }
  return nullptr;
}

// Collects the loads that paths through a hierarchical pin reach.
class HierPinLoads : public HierPinThruVisitor
{
public:
  HierPinLoads(PinSeq &loads) : loads_(loads) {}
  void visit(const Pin *,
             const Pin *load) override
  {
    loads_.push_back(load);
  }

private:
  PinSeq &loads_;
};

// What a -through names, found once: the leaf pins its pin list stands for,
// by instance, and for each net they are on the hierarchical pins that can
// stand for them.
const WriteInstanceSdc::Thru &
WriteInstanceSdc::findThru(ExceptionThru *exception_thru)
{
  auto found = thrus_.find(exception_thru);
  if (found != thrus_.end())
    return found->second;
  Thru &thru = thrus_[exception_thru];
  if (exception_thru->pins()) {
    for (const Pin *pin : *exception_thru->pins()) {
      if (network_->isHierarchical(pin)) {
        // The loads that the paths through the pin reach, as timing sees it.
        PinSeq loads;
        HierPinLoads visitor(loads);
        visitDrvrLoadsThruHierPin(pin, network_, &visitor);
        sort(loads, PinPathNameLess(network_));
        loads.erase(std::unique(loads.begin(), loads.end()), loads.end());
        thru.pins.insert(thru.pins.end(), loads.begin(), loads.end());
        thru.named_hier_pins.push_back({pin, loads});
      }
      else {
        thru.pins.push_back(pin);
        thru.named_leaf_pins.insert(pin);
      }
    }
    sort(thru.pins, PinPathNameLess(network_));
    thru.pins.erase(std::unique(thru.pins.begin(), thru.pins.end()), thru.pins.end());
    sort(thru.named_hier_pins, [this] (const auto &pin1, const auto &pin2) {
      return network_->pathNameLess(pin1.first, pin2.first);
    });
  }
  PinUSet listed(thru.pins.begin(), thru.pins.end());
  for (const Pin *pin : thru.pins) {
    for (const Instance *inst = network_->instance(pin);
         inst;
         inst = network_->parent(inst))
      thru.pins_in[inst].push_back(pin);
    if (!thru.pin_net.contains(pin))
      findThruNet(pin, listed, thru);
  }
  if (exception_thru->nets()) {
    for (const Net *net : sortByPathName(exception_thru->nets(), sdc_network_)) {
      auto &net_pins = thru.net_pins.emplace_back();
      NetConnectedPinIterator *pin_iter = network_->connectedPinIterator(net);
      while (pin_iter->hasNext()) {
        const Pin *pin = pin_iter->next();
        if (network_->isHierarchical(pin))
          net_pins[network_->instance(pin)].push_back(pin);
      }
      delete pin_iter;
    }
  }
  return thru;
}

// Walk the net of a listed pin once. A hierarchical pin on it can stand for
// its loads, the ones inside its instance for an input and the ones outside
// for an output, when all of them are listed.
void
WriteInstanceSdc::findThruNet(const Pin *pin,
                              const PinUSet &listed,
                              Thru &thru) const
{
  size_t net_index = thru.nets.size();
  ThruNet &net = thru.nets.emplace_back();
  thru.pin_net[pin] = net_index;
  PinSeq hier_pins;
  PinSeq drivers;
  size_t unlisted_loads = 0;
  std::unordered_map<const Instance*, size_t> unlisted_in;
  PinConnectedPinIterator *pin_iter = network_->connectedPinIterator(pin);
  while (pin_iter->hasNext()) {
    const Pin *connected = pin_iter->next();
    bool is_listed = listed.contains(connected);
    if (is_listed)
      thru.pin_net[connected] = net_index;
    if (network_->isHierarchical(connected))
      hier_pins.push_back(connected);
    else if (network_->isDriver(connected))
      drivers.push_back(connected);
    if (network_->isLoad(connected) && !network_->isHierarchical(connected)) {
      (is_listed ? net.listed_loads : unlisted_loads)++;
      for (const Instance *inst = network_->instance(connected);
           inst;
           inst = network_->parent(inst))
        (is_listed ? net.listed_in : unlisted_in)[inst]++;
    }
  }
  delete pin_iter;

  // A pin stands for every path to its loads only on a net with one driver:
  // with two, a path from the other driver does not go through it.
  if (drivers.size() != 1)
    return;
  // Two pins of an instance on one net, on the same side, stand for different
  // loads of it that the counts below do not tell apart: neither is used.
  std::map<std::pair<const Instance*, bool>, int> pins_of;
  for (const Pin *hier_pin : hier_pins)
    pins_of[{network_->instance(hier_pin),
             network_->direction(hier_pin)->isAnyOutput()}]++;
  for (const Pin *hier_pin : hier_pins) {
    const Instance *inst = network_->instance(hier_pin);
    bool is_output = network_->direction(hier_pin)->isAnyOutput();
    if (pins_of[{inst, is_output}] > 1)
      continue;
    auto count_in = [=] (const std::unordered_map<const Instance*, size_t> &counts) {
      auto found = counts.find(inst);
      return found == counts.end() ? 0 : found->second;
    };
    size_t listed_inside = count_in(net.listed_in);
    size_t unlisted_inside = count_in(unlisted_in);
    // The driver is on the other side of the pin from the loads.
    bool driver_inside = network_->isInside(drivers[0], inst);
    if (!is_output) {
      if (!driver_inside && listed_inside > 0 && unlisted_inside == 0)
        net.input_pins.try_emplace(inst, HierPin{hier_pin, inst, listed_inside});
    }
    else if (driver_inside && net.listed_loads > listed_inside
             && unlisted_loads == unlisted_inside)
      net.output_pins.push_back({hier_pin, inst, net.listed_loads - listed_inside});
  }
  std::stable_sort(net.output_pins.begin(), net.output_pins.end(),
                   [] (const HierPin &pin1, const HierPin &pin2) {
                     return pin1.load_count > pin2.load_count;
                   });
}

} // namespace sta
