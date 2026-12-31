// gtav - CPU topology and performance distribution for Android phones.
//
// Instead of a script (fixed core-count thresholds and phone model names), the renderer reads the
// phone's real CPU clusters from sysfs (max clock of every online core) and derives from them how
// many worker threads each job may use and which cores are the fast ones. Any modern phone with
// two or more core clocks gets a plan from its own hardware numbers.
#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace gtav::native::cpuplan {

struct Topology {
  int cores = 0;                  // online CPUs seen
  uint64_t max_khz = 0;           // clock of the fastest core
  uint64_t min_khz = 0;           // clock of the slowest core
  double score = 0.0;             // total capacity in fastest-core units (relative)
  double power = 0.0;             // estimated absolute CPU power: big-core GHz + 0.4 x little-core GHz
  bool homogeneous = false;       // one clock for every core (or clocks not readable)
  int prime_cpu = -1;             // the fastest core (last CPU id on a tie)
  std::vector<int> big_cpus;      // performance cluster(s), the prime core included
  std::vector<int> middle_cpus;   // big_cpus without the prime core
  std::vector<int> little_cpus;   // efficiency cluster
  std::string layout;             // for the log, e.g. "1+3+4@3250" (clusters fast to slow, max kHz)
};

struct Plan {
  double power = 0.0;        // the power estimate the plan is based on
  int tier = 0;              // 0 low, 1 mid, 2 high (from power)
  int record_workers = 0;      // baseline threads that finish the frame's draws (gtav_native_record_workers)
  int record_workers_min = 0;  // least the renderer may give the recording when the game's threads set the frame
  int record_workers_max = 0;  // most the renderer may give the recording when it sets the frame
  int hash_threads = 0;      // workers that hash guest data ahead (gtav_native_hash_threads)
  int pipeline_workers = 0;  // background Vulkan pipeline compilers
  int shader_workers = 0;    // background shader translators
  bool async_pipelines = true;
};

// Topology from sysfs. `root` is "/" normally; a test directory that holds
// sys/devices/system/cpu/cpuN/cpufreq/cpuinfo_max_freq can be passed instead.
Topology DetectTopology(const std::string& root = "/");

// The distribution algorithm (pure; used by Compute on the measured topology and by tests).
// record_workers is the baseline the phone starts with. The renderer moves it one step at a
// time inside [record_workers_min, record_workers_max] from the measured frame itself
// (renderer.cpp TuneRecordWorkers): up while recording sets the frame, down while the game's
// own threads or the GPU set it and the fast core is worth more to the game.
Plan Compute(const Topology& t);

// Topology and plan of this process (detected once).
const Topology& Current();
const Plan& CurrentPlan();

}  // namespace gtav::native::cpuplan
