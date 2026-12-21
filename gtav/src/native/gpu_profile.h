// gtav - GPU/device profiles for the Android port (POCO X7 Pro, POCO X7 and other Mali GPUs).
//
// The renderer picks one profile after it creates the Vulkan device. The profile decides which
// driver is used (the phone's own driver, or the Mesa PanVK custom driver for POCO X7), whether
// BC (DXT) textures must be decoded on the CPU, and which shader rules apply.
#pragma once

#include <string>

namespace gtav::native::gpu {

enum class Family { kAdreno, kMali, kOther };
enum class Driver { kSystem, kPanVk };
enum class Device { kGeneric, kAdreno, kMaliGeneric, kPocoX7, kPocoX7Pro };

struct Profile {
  const char* id;
  const char* label;
  Device device;
  Family family;
  Driver preferred_driver;
  bool allow_system_fallback;
  bool decode_bc;         // no textureCompressionBC: decode DXT1/3/5, DXN on the CPU
  bool lower_int64;       // shaders without shaderInt64: lower 64-bit integers to uvec2
  bool use_ubo_constants; // shader constants from uniform buffers (set 4), not device addresses
  bool rect_on_cpu;       // expand rect lists on the CPU (no geometry shader)
  bool point_float32;     // no linear filtering for R32F / D32
  bool zero_new_targets;  // new render targets start zeroed
  double render_scale;
};

// Inputs for SelectFor. The Detect() wrapper fills them from the process environment:
//   GTAV_DEVICE_MODEL, GTAV_SOC_MODEL  set by GameActivity (Build.MANUFACTURER + Build.MODEL, Build.SOC_MODEL)
//   GTAV_GPU_PROFILE                   optional profile id override
//   GTAV_GPU_DRIVER                    optional "system" or "panvk" override
//   GTAV_VULKAN_LOADER                 set by GameActivity when the PanVK loader and driver are present
struct Inputs {
  std::string vulkan_device; // VkPhysicalDeviceProperties.deviceName, e.g. "Mali-G720-Immortalis MC7"
  std::string model;         // device model, e.g. "Xiaomi POCO X7 Pro"
  std::string soc;           // SoC model, e.g. "MT6899" / "Dimensity 8400-Ultra"
  std::string profile_override;
  std::string driver_override;
  bool custom_driver_available = false;
};

// Pure selection (used by the tests and by Detect()).
const Profile& SelectFor(const Inputs& in);

// Select from the Android environment and the Vulkan device name.
const Profile& Detect(const std::string& vulkan_device_name, const std::string& model, const std::string& soc);

// The profile active in this process. Defaults to the generic profile until SetCurrent().
const Profile& Current();
void SetCurrent(const Profile* profile);
void ResetForTesting();

// True when guest BC textures must be decoded on the CPU (profile's decode_bc, or iOS default).
bool DecodeBC();

const char* DriverName(Driver driver);
const char* FamilyName(Family family);

}  // namespace gtav::native::gpu
