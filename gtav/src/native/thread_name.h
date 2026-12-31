// gtav - name the native threads so per-thread CPU tables (bench.sh, top -H) and profilers can tell
// them apart. A std::thread inherits its creator's comm on Linux, so the renderer's record thread
// used to show up under the guest D3D thread's name ("XThread...").
#pragma once

#if defined(__ANDROID__)
#include "device_plan.h"
#endif

#if defined(_WIN32)
#include <windows.h>
#else
#include <pthread.h>
#include <time.h>
#endif
#if defined(__ANDROID__)
#include <sched.h>
#include <sys/resource.h>
#include <unistd.h>
#endif

namespace gtav::native {
inline void NameThread(const char* name) {  // at most 15 characters on Linux
#if defined(_WIN32)
  wchar_t w[64];
  int i = 0;
  for (; name[i] && i < 63; i++) w[i] = wchar_t(name[i]);
  w[i] = 0;
  SetThreadDescription(GetCurrentThread(), w);
#elif defined(__APPLE__)
  pthread_setname_np(name);
#else
  pthread_setname_np(pthread_self(), name);
#endif
}
// Android: a background helper thread (shader and pipeline compiles) goes to the little cores
// (the lower half of the CPUs) at low priority, so the renderer's record thread (prime core) and
// the game's threads (middle cores) are not preempted by it. Child processes inherit the mask.
// `nice` is the priority: 10 for the shader translators (throughput), 0 for the pipeline compiles
// (the draws of the frame wait on them: at nice 10, behind four shader translators on the same
// four little cores, one pipeline compile took 16 s on average and up to 187 s).
inline void PinBackgroundThread(int nice = 10) {
#if defined(__ANDROID__)
  // The little cores of the measured CPU layout (device_plan), so this follows the phone's real
  // clusters instead of a fixed half of the CPU numbers.
  const auto& little = cpuplan::Current().little_cpus;
  if (!little.empty()) {
    cpu_set_t set;
    CPU_ZERO(&set);
    for (int c : little) CPU_SET(c, &set);
    sched_setaffinity(0, sizeof(set), &set);
  }
  setpriority(PRIO_PROCESS, 0, nice);
#else
  (void)nice;
#endif
}

// CPU time the calling thread has used, in ms (0 where there is no cheap per-thread clock).
inline double ThreadCpuMs() {
#if defined(_WIN32)
  return 0.0;
#else
  timespec ts{};
  if (clock_gettime(CLOCK_THREAD_CPUTIME_ID, &ts) != 0) return 0.0;
  return double(ts.tv_sec) * 1e3 + double(ts.tv_nsec) * 1e-6;
#endif
}
}  // namespace gtav::native
