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

#pragma once

#include <optional>
#include <string>

#include "NetworkClass.hh"

namespace sta {

class Scene;
class Sta;

class WriteInstanceSdcOptions
{
public:
  // A comment line for the head of each file.
  std::string comment;
  // Write only -max input and output delays, no -min.
  bool setup_only = false;
  // The -max delays are this share of their clock's period instead of the
  // timing of the logic outside the instance, whose slew (for the inputs) or
  // load (for the outputs) is then not written.
  std::optional<float> input_fraction;
  std::optional<float> output_fraction;
  // Multiplies every delay written.
  float input_derate = 1.0;
  float output_derate = 1.0;
};

// Write an SDC for each hierarchical instance of instances (all of them when
// it is empty) into dir, so that the instance timed alone is constrained as
// it is inside the design: its clocks, input and output delays from the
// arrival and required times at its ports, the slew at its inputs and the
// load on its outputs, and the design's exceptions with names made relative
// to the instance.
//
// dir/<instance path>.sdc  One file per instance.
// dir/index.json           Instance path -> module name and SDC file.
// dir/instance_sdc.rpt     Per instance, its clocks and each exception that
//                          was not carried over as it is.
void
writeInstanceSdc(const std::string &dir,
                 const InstanceSeq &instances,
                 const WriteInstanceSdcOptions &options,
                 const Scene *scene,
                 Sta *sta);

} // namespace sta
