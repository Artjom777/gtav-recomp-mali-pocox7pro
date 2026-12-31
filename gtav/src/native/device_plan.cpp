// gtav - CPU topology and performance distribution for Android (see device_plan.h).
//
// The algorithm: read the max clock of every online CPU, group cores with the same clock into
// clusters (a drop of more than 5% starts a new, slower cluster), call the slowest cluster the
// efficiency (little) cores and the rest the performance (big) cores. Any core count works
// (4, 6, 8, 10 or more cores; any number of clusters). From the measured layout:
//   - power: estimated CPU strength = big-core GHz + 0.4 x little-core GHz (a small core does
//     about 40% of the work of a big core per clock). This checks how powerful the phone is,
//     not just how many cores it has: tier low < 7, mid 7-12, high >= 12.
//   - record workers: the parallel draw recording needs spare big cores. Two big cores stay with
//     the game's main and render threads, one more for each worker (cap 4), and never more than
//     cores - 3. Low-power phones (power < 8) start with recording on the render thread alone.
//     The plan gives a band the renderer tunes from the measured frame (record_workers_min ..
//     record_workers_max): every spare fast core beyond the main thread can join the recording
//     while it sets the frame, and any of them is given back to the game (down to 0) while the
//     game's threads or the GPU set the frame.
//   - hash threads: one per little core minus one (the renderer keeps a core free for its own
//     hashing), 1 to 4; the tier caps it (mid 2, low 1).
//   - pipeline and shader compilers: on the little cluster (one per little core, 2 to 6).
// A phone whose clocks are not readable falls back to a homogeneous plan from its core count
// (assumed 1.8 GHz per core for the power estimate).
#include "device_plan.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <string>
#include <vector>

#if defined(_WIN32)
#include <windows.h>
#else
#include <unistd.h>
#endif

namespace gtav::native::cpuplan {
namespace {

std::string Join(const std::string& a, const std::string& b) {
  if (a.empty()) return b;
  if (a.back() == '/' || a.back() == '\\') return a + b;
  return a + "/" + b;
}

std::string Trim(std::string s) {
  while (!s.empty() && (s.back() == '\n' || s.back() == '\r' || s.back() == ' ' || s.back() == '\t')) s.pop_back();
  return s;
}

bool ReadFile(const std::string& path, std::string& out) {
  std::ifstream in(path);
  if (!in) return false;
  std::getline(in, out);
  out = Trim(out);
  return !out.empty();
}

uint64_t ReadNumber(const std::string& path) {
  std::string s;
  if (!ReadFile(path, s)) return 0;
  return std::strtoull(s.c_str(), nullptr, 10);
}

int ConfCpus() {
#if defined(_WIN32)
  return int(GetActiveProcessorCount(ALL_PROCESSOR_GROUPS));
#else
  long n = sysconf(_SC_NPROCESSORS_CONF);
  return n > 0 ? int(n) : 0;
#endif
}

// "0-3" or "0-1,4-7" or "0" -> CPU ids.
std::vector<int> ParseList(const std::string& s) {
  std::vector<int> out;
  size_t i = 0;
  while (i < s.size()) {
    while (i < s.size() && (s[i] == ' ' || s[i] == ',')) i++;
    if (i >= s.size()) break;
    int a = std::atoi(s.c_str() + i);
    while (i < s.size() && s[i] >= '0' && s[i] <= '9') i++;
    int b = a;
    if (i < s.size() && s[i] == '-') {
      i++;
      b = std::atoi(s.c_str() + i);
      while (i < s.size() && s[i] >= '0' && s[i] <= '9') i++;
    }
    if (b < a) std::swap(a, b);
    if (b - a > 256) b = a + 256;
    for (int c = a; c <= b; c++) out.push_back(c);
  }
  return out;
}

std::vector<int> OnlineCpus(const std::string& sys) {
  std::string present;
  if (ReadFile(Join(sys, "present"), present)) return ParseList(present);
  std::vector<int> out;
  if (ReadFile(Join(sys, "online"), present)) {
    out = ParseList(present);
    if (!out.empty()) return out;
  }
  const int n = std::min(ConfCpus(), 128);
  for (int i = 0; i < n; i++) out.push_back(i);
  return out;
}

uint64_t CpuMaxKhz(const std::string& sys, int cpu) {
  const std::string dir = Join(Join(sys, "cpu" + std::to_string(cpu)), "cpufreq");
  if (uint64_t v = ReadNumber(Join(dir, "cpuinfo_max_freq"))) return v;
  return ReadNumber(Join(dir, "scaling_max_freq"));
}

bool CpuOnline(const std::string& sys, int cpu) {
  std::string s;
  const std::string path = Join(Join(sys, "cpu" + std::to_string(cpu)), "online");
  if (!ReadFile(path, s)) return true;  // cpu0 has no online file
  return s != "0";
}

}  // namespace

Topology DetectTopology(const std::string& root) {
  Topology t;
  const std::string sys = Join(Join(Join(Join(root, "sys"), "devices"), "system"), "cpu");
  std::vector<std::pair<int, uint64_t>> cores;  // cpu, max kHz
  for (int cpu : OnlineCpus(sys)) {
    if (!CpuOnline(sys, cpu)) continue;
    cores.emplace_back(cpu, CpuMaxKhz(sys, cpu));
  }
  t.cores = int(cores.size());
  if (t.cores == 0) t.cores = ConfCpus();
  if (t.cores == 0) return t;

  uint64_t known = 0;
  for (auto& [cpu, khz] : cores) {
    if (khz) known = known ? std::max(known, khz) : khz;
  }
  // Clocks not readable at all: homogeneous fallback from the core count.
  if (known == 0) {
    t.max_khz = t.min_khz = 0;
    t.homogeneous = true;
    t.score = double(t.cores);
    t.power = double(t.cores) * 1.17;  // assumed 1.8 GHz per core, 0.65 weight (as homogeneous)
    t.layout = std::to_string(t.cores) + "c";
    for (int i = 0; i < t.cores; i++) (i < t.cores / 2 ? t.little_cpus : t.big_cpus).push_back(i);
    t.prime_cpu = t.cores - 1;
    for (int cpu : t.big_cpus)
      if (cpu != t.prime_cpu) t.middle_cpus.push_back(cpu);
    return t;
  }
  // A core with no clock gets the slowest known clock (no reason to treat it as fast).
  uint64_t lowest_known = known;
  for (auto& [cpu, khz] : cores)
    if (khz) lowest_known = std::min(lowest_known, khz);
  for (auto& [cpu, khz] : cores)
    if (!khz) khz = lowest_known;

  std::sort(cores.begin(), cores.end(), [](const auto& a, const auto& b) {
    return a.second != b.second ? a.second > b.second : a.first > b.first;
  });
  t.max_khz = cores.front().second;
  t.min_khz = cores.back().second;
  double sum = 0;
  for (auto& [cpu, khz] : cores) sum += double(khz) / double(t.max_khz);
  t.score = sum;

  // Clusters: cores with the same clock (a drop of more than 5% starts a new, slower cluster).
  struct Cluster {
    uint64_t khz;
    std::vector<int> cpus;
  };
  std::vector<Cluster> clusters;
  for (auto& [cpu, khz] : cores) {
    if (clusters.empty() || double(khz) < double(clusters.back().khz) * 0.95) {
      clusters.push_back(Cluster{khz, {cpu}});
    } else {
      clusters.back().cpus.push_back(cpu);
    }
  }
  t.homogeneous = clusters.size() <= 1;
  for (size_t i = 0; i < clusters.size(); i++) {
    if (i) t.layout += "+";
    t.layout += std::to_string(clusters[i].cpus.size());
  }
  t.layout += "@" + std::to_string(t.max_khz / 1000);

  if (t.homogeneous) {
    // One class of cores: split the CPUs in the lower and the upper half (little / big), the
    // last CPU is the prime core, as the thread placement always assumed.
    std::vector<int> all = clusters.front().cpus;
    std::sort(all.begin(), all.end());
    const size_t half = all.size() / 2;
    for (size_t i = 0; i < all.size(); i++)
      (i < half ? t.little_cpus : t.big_cpus).push_back(all[i]);
    t.prime_cpu = all.back();
    for (int cpu : t.big_cpus)
      if (cpu != t.prime_cpu) t.middle_cpus.push_back(cpu);
  } else {
    t.little_cpus = clusters.back().cpus;  // the slowest cluster is the efficiency cluster
    for (size_t i = 0; i + 1 < clusters.size(); i++)
      for (int cpu : clusters[i].cpus) t.big_cpus.push_back(cpu);
    t.prime_cpu = clusters.front().cpus.front();  // fastest core, last cpu id on a tie
    for (int cpu : t.big_cpus)
      if (cpu != t.prime_cpu) t.middle_cpus.push_back(cpu);
  }
  std::sort(t.big_cpus.begin(), t.big_cpus.end());
  std::sort(t.middle_cpus.begin(), t.middle_cpus.end());
  std::sort(t.little_cpus.begin(), t.little_cpus.end());

  // Estimated absolute CPU power (GHz-weighted): a small core does about 40% of a big core's
  // work per clock; cores of unknown class (homogeneous) count 65%.
  auto sum_ghz = [](const std::vector<int>& cpus, const std::vector<std::pair<int, uint64_t>>& all) {
    double sum = 0;
    for (int cpu : cpus)
      for (auto& [id, khz] : all)
        if (id == cpu) sum += double(khz) / 1e6;
    return sum;
  };
  const double big_ghz = sum_ghz(t.big_cpus, cores);
  const double little_ghz = sum_ghz(t.little_cpus, cores);
  t.power = t.homogeneous ? 0.65 * (big_ghz + little_ghz) : big_ghz + 0.4 * little_ghz;
  return t;
}

Plan Compute(const Topology& t) {
  Plan p;
  const int cores = std::max(1, t.cores);
  // Power estimate: from the topology when it was measured, else derived from the core count.
  p.power = t.power > 0 ? t.power : double(cores) * 1.8;
  p.tier = p.power >= 12.0 ? 2 : p.power >= 7.0 ? 1 : 0;
  p.async_pipelines = true;
  p.shader_workers = std::clamp(cores / 2, 2, 8);
  if (cores < 4) {
    p.record_workers = 0;
    p.record_workers_min = 0;
    p.record_workers_max = 0;
    p.hash_threads = 0;
    p.pipeline_workers = std::max(1, cores / 2);
    return p;
  }
  // The big-cores list holds every core when the phone is homogeneous (upper half), so the same
  // formulas work for any core count and any number of clusters.
  const int fast = int(t.big_cpus.size()) > 0 ? int(t.big_cpus.size()) : cores / 2;
  const int slow = std::max(1, cores - fast);
  // Two big cores stay with the game's main and render threads; every big core beyond them
  // records a chunk of the frame in parallel (up to three, and never more than cores - 3).
  p.record_workers = std::clamp(fast - 2, 0, 4);
  p.record_workers = std::min(p.record_workers, std::max(0, cores - 3));
  if (p.power < 8.0) p.record_workers = 0;
  // One hash worker per little core minus one (1 to 4).
  p.hash_threads = std::clamp(slow - 1, 1, 4);
  p.pipeline_workers = std::clamp(std::min(slow, cores - 2), 2, 6);
  // The power tier caps the distribution of weaker phones.
  if (p.tier == 1) {
    p.record_workers = std::min(p.record_workers, 2);
    p.hash_threads = std::min(p.hash_threads, 2);
    p.pipeline_workers = std::min(p.pipeline_workers, 4);
  } else if (p.tier == 0) {
    p.record_workers = 0;
    p.hash_threads = 1;
    p.pipeline_workers = std::min(p.pipeline_workers, 3);
    p.shader_workers = std::min(p.shader_workers, 2);
  }
  // The frame's recording is what sets the frame on most phones (35-43 ms of a 20-30 fps frame on
  // the POCO X7 Pro, measured 12-22). The baseline above always stays; one more fast core beyond
  // the main thread and the record thread can join the recording when the run itself shows that
  // recording is the limit (renderer.cpp TuneRecordWorkers measures record ms against the frame
  // interval and gives the core back to the game when it is not). Phones of the low tier and
  // phones whose recording already uses every capped worker get no extra (max == baseline).
  // Adaptive band: the renderer moves the record workers inside it from the measured frame
  // (renderer.cpp TuneRecordWorkers). The floor is the render thread alone (0) for every tier:
  // when the game's own threads are behind, the fast cores go back to the game.
  p.record_workers_min = 0;
  p.record_workers_max = p.record_workers;
  if (p.record_workers > 0 && p.tier > 0) {
    // Every fast core except the prime (the game's main thread) and the render thread can join
    // the recording, at most 4 (3 keeps one core per frame stage on most phones; bigger phones
    // get 4).
    const int spare = std::min(std::clamp(fast - 1, 0, 4), std::max(0, cores - 3));
    const int cap = p.tier == 1 ? 2 : 4;
    p.record_workers_max = std::max(p.record_workers, std::min(spare, cap));
  }
  return p;
}

const Topology& Current() {
  static const Topology t = DetectTopology("/");
  return t;
}

const Plan& CurrentPlan() {
  static const Plan p = Compute(Current());
  return p;
}

}  // namespace gtav::native::cpuplan
