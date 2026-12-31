// gtav - CPU topology and performance distribution for Android (see device_plan.h).
//
// The algorithm: read the max clock of every online CPU, group cores with the same clock into
// clusters (a drop of more than 5% starts a new, slower cluster), call the slowest cluster the
// efficiency (little) cores and the rest the performance (big) cores. From that:
//   - record workers: the parallel draw recording needs spare big cores. Two big cores stay with
//     the game's main and render threads, one more for each worker (cap 3). Phones with fewer
//     than three big cores (or low total capacity) record on the render thread alone.
//   - hash threads: one per little core minus one (the renderer keeps a core free for its own
//     hashing), 1 to 4.
//   - pipeline and shader compilers: on the little cluster (one per little core, 3 to 6).
// A phone whose clocks are not readable falls back to a homogeneous plan from its core count.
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
  return t;
}

Plan Compute(const Topology& t) {
  Plan p;
  const int cores = std::max(1, t.cores);
  const double score = t.score > 0 ? t.score : double(cores);
  p.async_pipelines = true;
  p.shader_workers = std::max(2, cores / 2);
  if (cores < 4) {
    p.record_workers = 0;
    p.hash_threads = 0;
    p.pipeline_workers = std::max(1, cores / 2);
    return p;
  }
  if (t.homogeneous) {
    // Every core is the same speed: the game's threads share them all, so workers are only added
    // on phones with enough cores and capacity.
    p.record_workers = cores >= 8 ? 2 : cores >= 6 ? 1 : 0;
    if (score < 4.0) p.record_workers = 0;
    p.hash_threads = std::clamp(cores / 2 - 1, 1, 3);
    p.pipeline_workers = std::clamp(cores / 2, 3, 6);
  } else {
    // Two big cores stay with the game's main and render threads; every big core beyond them
    // records a chunk of the frame in parallel (up to three).
    const int big = int(t.big_cpus.size());
    p.record_workers = (big >= 3 && score >= 4.0) ? std::clamp(big - 2, 0, 3) : 0;
    // One hash worker per little core minus one (1 to 4).
    p.hash_threads = std::clamp(int(t.little_cpus.size()) - 1, 1, 4);
    p.pipeline_workers = std::clamp(int(t.little_cpus.size()), 3, 6);
  }
  if (cores < 6) p.record_workers = 0;
  if (score < 3.0) p.hash_threads = std::min(p.hash_threads, 1);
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
