// gtav - GPU/device profiles for Android (see gpu_profile.h).

#include "gpu_profile.h"

#include <algorithm>
#include <atomic>
#include <cctype>
#include <cstdlib>
#include <string>

#if defined(__APPLE__)
#include <TargetConditionals.h>
#endif

namespace gtav::native::gpu {
namespace {

std::string Lower(std::string s) {
  for (char& c : s) c = char(std::tolower(static_cast<unsigned char>(c)));
  return s;
}

bool Contains(const std::string& s, const char* needle) {
  return s.find(needle) != std::string::npos;
}

const char* Env(const char* name) {
  const char* v = std::getenv(name);
  return v ? v : "";
}

// The generic desktop/unknown profile keeps the renderer's existing behavior.
constexpr Profile kGeneric = {
    "generic", "Generic Vulkan GPU", Device::kGeneric, Family::kOther, Driver::kSystem, true,
    false, false, true, false, false, true, 1.0};

// Adreno (Galaxy S23 FE and other Snapdragon phones): no shaderInt64 on many drivers (Vulkan 1.1),
// uniform-buffer constants are much faster than device-address loads, and the rect-list geometry
// shader asserts in the Adreno compiler.
constexpr Profile kAdreno = {
    "adreno", "Adreno (system Vulkan driver)", Device::kAdreno, Family::kAdreno, Driver::kSystem, true,
    false, true, true, true, true, true, 1.0};

// Mali Valhall (G615, G720): no textureCompressionBC on the drivers shipped with POCO X7 / X7 Pro,
// so DXT textures are decoded on the CPU. 64-bit integers are lowered anyway: the lowering is
// valid on Mali and is also required when the POCO X7 runs the Mesa PanVK driver.
constexpr Profile kMaliG720 = {
    "mali-g720", "Mali-G720 (system Vulkan driver)", Device::kMaliGeneric, Family::kMali, Driver::kSystem,
    true, true, true, true, true, true, true, 1.0};
constexpr Profile kMaliG615 = {
    "mali-g615", "Mali-G615 (system Vulkan driver)", Device::kMaliGeneric, Family::kMali, Driver::kSystem,
    true, true, true, true, true, true, true, 1.0};

// POCO X7 Pro: Dimensity 8400-Ultra, Mali-G720 MC7, ARM system driver r49p1 (Vulkan 1.3).
constexpr Profile kPocoX7Pro = {
    "poco-x7-pro", "POCO X7 Pro (Mali-G720 MC7, ARM system driver)", Device::kPocoX7Pro, Family::kMali,
    Driver::kSystem, true, true, true, true, true, true, true, 1.0};

// POCO X7: Dimensity 7300-Ultra, Mali-G615 MC2. The stock r44p1 driver shows a black picture with
// some tile/aliasing paths, so the game prefers the Mesa PanVK custom driver (kbase CSF v11).
constexpr Profile kPocoX7PanVk = {
    "poco-x7", "POCO X7 (Mali-G615 MC2, Mesa PanVK custom driver)", Device::kPocoX7, Family::kMali,
    Driver::kPanVk, true, true, true, true, true, true, true, 1.0};

// Fallback when the custom driver is not packaged or the user forces GTAV_GPU_DRIVER=system.
constexpr Profile kPocoX7System = {
    "poco-x7-system", "POCO X7 (Mali-G615 MC2, ARM system driver fallback)", Device::kPocoX7, Family::kMali,
    Driver::kSystem, true, true, true, true, true, true, true, 1.0};

const Profile* g_current = &kGeneric;

}  // namespace

const char* DriverName(Driver driver) {
  return driver == Driver::kPanVk ? "mesa-panvk" : "system";
}

const char* FamilyName(Family family) {
  switch (family) {
    case Family::kAdreno: return "adreno";
    case Family::kMali: return "mali";
    default: return "other";
  }
}

const Profile& SelectFor(const Inputs& in) {
  const std::string gpu = Lower(in.vulkan_device);
  const std::string model = Lower(in.model);
  const std::string soc = Lower(in.soc);
  const std::string override_id = Lower(in.profile_override);
  const std::string driver = Lower(in.driver_override);

  auto by_id = [](const std::string& id) -> const Profile* {
    if (id == "poco-x7-pro") return &kPocoX7Pro;
    if (id == "poco-x7") return &kPocoX7PanVk;
    if (id == "poco-x7-system") return &kPocoX7System;
    if (id == "mali-g720") return &kMaliG720;
    if (id == "mali-g615") return &kMaliG615;
    if (id == "adreno") return &kAdreno;
    if (id == "generic") return &kGeneric;
    return nullptr;
  };
  if (const Profile* p = by_id(override_id)) return *p;

#if defined(GTAV_UNIVERSAL)
  // Universal APK: system Vulkan driver and one generic profile on every phone (no per-chip
  // detection or tuning). GTAV_GPU_PROFILE / GTAV_GPU_DRIVER overrides above and below still work.
  return kGeneric;
#endif

  const bool poco_x7_pro_model =
      Contains(model, "poco x7 pro") || Contains(model, "poco x7pro") || Contains(model, "2412dpc0");
  const bool poco_x7_model = !poco_x7_pro_model &&
                             (Contains(model, "poco x7") || Contains(model, "poco x7 5g"));

  const bool mali_g720 = Contains(gpu, "mali-g720") || Contains(gpu, "immortalis-g720");
  const bool mali_g615 = Contains(gpu, "mali-g615");
  const bool mali = mali_g720 || mali_g615 || Contains(gpu, "mali") || Contains(gpu, "immortalis");
  (void)soc;  // kept in Inputs for logging/overrides; model + Vulkan name identify the POCO phones

  // POCO X7 Pro: pick by model even if the Vulkan name is not readable yet. Other Mali-G720
  // phones (for example Xiaomi 15T) share the Mali rules but are not reported as a POCO X7 Pro.
  if (poco_x7_pro_model) return kPocoX7Pro;

  // POCO X7 (regular): custom PanVK driver when available, system driver otherwise.
  const bool is_poco_x7 = poco_x7_model;
  if (is_poco_x7) {
    if (driver == "system" || driver == "arm" || driver == "stock") return kPocoX7System;
    if (driver == "panvk" || driver == "mesa-panvk") return in.custom_driver_available ? kPocoX7PanVk : kPocoX7System;
    return in.custom_driver_available ? kPocoX7PanVk : kPocoX7System;
  }

  if (mali_g720) {
    // Another Dimensity 8400 / G720 phone (for example Xiaomi 15T): same Mali rules, system driver.
    return kMaliG720;
  }
  if (mali_g615) {
    if ((driver == "panvk" || driver == "mesa-panvk") && in.custom_driver_available) return kPocoX7PanVk;
    return kMaliG615;
  }
  if (mali) return kMaliG720;  // generic Mali: no BC compression, CPU rect lists, 64-bit lowering
  if (Contains(gpu, "adreno")) return kAdreno;
  return kGeneric;
}

const Profile& Detect(const std::string& vulkan_device_name, const std::string& model, const std::string& soc) {
  Inputs in;
  in.vulkan_device = vulkan_device_name;
  in.model = model;
  in.soc = soc;
  in.profile_override = Env("GTAV_GPU_PROFILE");
  in.driver_override = Env("GTAV_GPU_DRIVER");
  in.custom_driver_available = Env("GTAV_VULKAN_LOADER")[0] != '\0';
  return SelectFor(in);
}

const Profile& Current() { return *g_current; }

void SetCurrent(const Profile* profile) { g_current = profile ? profile : &kGeneric; }

void ResetForTesting() { g_current = &kGeneric; }

bool DecodeBC() {
#if defined(__APPLE__) && TARGET_OS_IPHONE
  return true;  // Apple phone GPUs have never had BC formats
#else
  return g_current->decode_bc;
#endif
}

}  // namespace gtav::native::gpu
