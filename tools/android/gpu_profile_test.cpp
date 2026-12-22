// Host test for gtav/src/native/gpu_profile.cpp (no Android or Vulkan dependencies).
// Build and run: tools/android/test_gpu_profiles.sh
#include <cassert>
#include <cstdio>
#include <cstring>
#include <string>

#include "gpu_profile.h"

using namespace gtav::native::gpu;

static bool Same(const char* a, const char* b) { return std::strcmp(a, b) == 0; }

int main() {
  // POCO X7 Pro: Dimensity 8400-Ultra, Mali-G720 MC7, ARM system driver.
  {
    Inputs in;
    in.vulkan_device = "Mali-G720-Immortalis MC7";
    in.model = "Xiaomi POCO X7 Pro";
    in.soc = "MT6899";
    const Profile& p = SelectFor(in);
    assert(Same(p.id, "poco-x7-pro"));
    assert(p.device == Device::kPocoX7Pro);
    assert(p.family == Family::kMali);
    assert(p.preferred_driver == Driver::kSystem);
    assert(p.decode_bc && p.lower_int64 && p.use_ubo_constants && p.rect_on_cpu);
    assert(p.render_scale == 1.0);  // standard native resolution (1280x720 targets)
  }

  // POCO X7 (regular): Dimensity 7300-Ultra, Mali-G615 MC2, custom PanVK driver when packaged.
  {
    Inputs in;
    in.vulkan_device = "Mali-G615 MC2";
    in.model = "POCO X7";
    in.soc = "MT6878";
    in.custom_driver_available = true;
    const Profile& p = SelectFor(in);
    assert(Same(p.id, "poco-x7"));
    assert(p.device == Device::kPocoX7);
    assert(p.family == Family::kMali);
    assert(p.preferred_driver == Driver::kPanVk);
    assert(p.allow_system_fallback);
    assert(p.decode_bc && p.lower_int64 && p.use_ubo_constants && p.rect_on_cpu);
  }

  // POCO X7 without the PanVK library: same device profile, system driver fallback.
  {
    Inputs in;
    in.vulkan_device = "Mali-G615 MC2";
    in.model = "POCO X7";
    in.soc = "MT6878";
    in.custom_driver_available = false;
    const Profile& p = SelectFor(in);
    assert(Same(p.id, "poco-x7-system"));
    assert(p.preferred_driver == Driver::kSystem);
    assert(p.family == Family::kMali);
  }

  // POCO X7 with an explicit system-driver override.
  {
    Inputs in;
    in.vulkan_device = "Mali-G615 MC2";
    in.model = "POCO X7";
    in.soc = "MT6878";
    in.driver_override = "system";
    in.custom_driver_available = true;
    assert(Same(SelectFor(in).id, "poco-x7-system"));
  }

  // POCO X7 Pro model with the Vulkan name missing still gets the POCO X7 Pro profile.
  {
    Inputs in;
    in.model = "Xiaomi 2412DPC0AG";
    const Profile& p = SelectFor(in);
    assert(Same(p.id, "poco-x7-pro"));
  }

  // Same Mali-G720 SoC in another phone: generic Mali-G720 rules (no BC support).
  {
    Inputs in;
    in.vulkan_device = "Mali-G720-Immortalis MC10";
    in.model = "Xiaomi 15T";
    in.soc = "Dimensity 8400-Ultra";
    const Profile& p = SelectFor(in);
    assert(Same(p.id, "mali-g720"));
    assert(p.family == Family::kMali && p.decode_bc);
  }

  // Generic Mali-G615 (for example Redmi Note 14 Pro 5G).
  {
    Inputs in;
    in.vulkan_device = "Mali-G615 MC2";
    in.model = "Redmi Note 14 Pro 5G";
    in.soc = "MT6878";
    const Profile& p = SelectFor(in);
    assert(Same(p.id, "mali-g615"));
    assert(p.family == Family::kMali && p.decode_bc);
  }

  // Existing Adreno path is unchanged.
  {
    Inputs in;
    in.vulkan_device = "Adreno (TM) 730";
    in.model = "SM-S711U";
    const Profile& p = SelectFor(in);
    assert(Same(p.id, "adreno"));
    assert(p.family == Family::kAdreno);
    assert(p.lower_int64 && p.use_ubo_constants && p.rect_on_cpu && !p.decode_bc);
  }

  // Explicit profile override and unknown GPU fallback.
  {
    Inputs in;
    in.vulkan_device = "Unknown GPU";
    in.profile_override = "poco-x7";
    assert(Same(SelectFor(in).id, "poco-x7"));
    in.profile_override.clear();
    assert(Same(SelectFor(in).id, "generic"));
  }

  // Runtime current profile controls CPU BC decoding.
  ResetForTesting();
  assert(!DecodeBC());
  SetCurrent(&SelectFor(Inputs{"Mali-G720-Immortalis MC7", "POCO X7 Pro", "MT6899", "", "", false}));
  assert(DecodeBC());
  ResetForTesting();
  assert(!DecodeBC());

  std::puts("gpu_profile_test: all checks passed");
  return 0;
}
