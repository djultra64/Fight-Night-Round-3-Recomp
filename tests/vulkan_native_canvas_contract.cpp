// Runs the real Vulkan plugin, without the game, on a software driver: clears
// and resolves the three scene surfaces of a guest canvas and compares every
// pixel of the planes, then samples one through its handle.
// Compiled with -fno-access-control. Work: djultra64.
#include <algorithm>
#include <bit>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

#include <rex/cvar.h>
#include <rex/graphics/fnr3_native_canvas.h>
#include <rex/graphics/graphics_system.h>
#include <rex/graphics/pipeline/texture/util.h>
#include <rex/graphics/register_file.h>
#include <rex/graphics/registers.h>
#include <rex/graphics/vulkan/command_processor.h>
#include <rex/graphics/vulkan/graphics_system.h>
#include <rex/graphics/vulkan/render_target_cache.h>
#include <rex/graphics/vulkan/shared_memory.h>
#include <rex/graphics/vulkan/texture_cache.h>
#include <rex/graphics/xenos.h>
#include <rex/system/xmemory.h>
#include <rex/ui/vulkan/provider.h>
#include <rex/ui/vulkan/util.h>

namespace canvas = fnr3::port::canvas;
using namespace rex;
using namespace rex::graphics;
using namespace rex::graphics::vulkan;

static canvas::PlaneBridge g_bridge;
extern "C" FNR3_PLANE_BRIDGE_EXPORT canvas::PlaneBridge* Fnr3GetPlaneBridge() { return &g_bridge; }

#define CHECK(condition, ...)                              \
  do {                                                     \
    if (!(condition)) {                                    \
      std::fprintf(stderr, "FAILED %s:%d: ", __FILE__, __LINE__); \
      std::fprintf(stderr, __VA_ARGS__);                   \
      std::fprintf(stderr, "\n");                          \
      std::_Exit(1);                                       \
    }                                                      \
  } while (0)

class HeadlessSystem : public VulkanGraphicsSystem {
 public:
  void Open(memory::Memory* memory) {
    memory_ = memory;
    CreateProvider(false);
    CHECK(provider_ && provider(), "no Vulkan provider");
  }
};

struct Rect {
  uint32_t left, top, right, bottom;
};

struct Probe {
  VulkanCommandProcessor& processor;
  memory::Memory& memory;
  uint32_t width, height, pitch;
  uint32_t* registers;
  uint32_t vertices = 0;
  uint32_t samples = 1;  // Register value: 2x.

  void Vertices(const Rect& rect) {
    // Three corners, as the driver of the title writes them.
    const float corners[6] = {float(rect.left),  float(rect.top),    float(rect.right),
                              float(rect.top),   float(rect.right),  float(rect.bottom)};
    auto* out = memory.TranslatePhysical<uint32_t*>(vertices);
    for (int i = 0; i < 6; ++i) out[i] = __builtin_bswap32(std::bit_cast<uint32_t>(corners[i] - 0.5f));
    registers[XE_GPU_REG_SHADER_CONSTANT_FETCH_00_0] = vertices | 3;
    registers[XE_GPU_REG_SHADER_CONSTANT_FETCH_00_0 + 1] = 2 | 6 << 2;
  }

  // rect: pixels of the surface. The destination is relative to a full plane.
  void Copy(const Rect& rect, uint32_t base_tile, bool depth, uint32_t destination, bool clear,
            uint32_t clear_value) {
    registers[XE_GPU_REG_RB_SURFACE_INFO] = pitch | samples << 16;
    registers[XE_GPU_REG_RB_COLOR_INFO] = depth ? 0 : base_tile;
    registers[XE_GPU_REG_RB_DEPTH_INFO] = depth ? base_tile : 0;
    registers[XE_GPU_REG_PA_SC_WINDOW_OFFSET] = 0;
    registers[XE_GPU_REG_PA_SC_WINDOW_SCISSOR_TL] = 0x80000000u;
    registers[XE_GPU_REG_PA_SC_WINDOW_SCISSOR_BR] = 8192 | 8192 << 16;
    registers[XE_GPU_REG_PA_SC_SCREEN_SCISSOR_TL] = 0;
    registers[XE_GPU_REG_PA_SC_SCREEN_SCISSOR_BR] = 8192 | 8192 << 16;
    registers[XE_GPU_REG_PA_SU_VTX_CNTL] = 0;
    registers[XE_GPU_REG_PA_SU_SC_MODE_CNTL] = 0;
    // Color averages both samples; depth takes the first.
    registers[XE_GPU_REG_RB_COPY_CONTROL] =
        (depth ? 4 : samples ? 4 << 4 : 0) | (clear ? depth ? 1 << 9 : 1 << 8 : 0);
    registers[XE_GPU_REG_RB_COPY_DEST_BASE] = destination;
    registers[XE_GPU_REG_RB_COPY_DEST_PITCH] = pitch | height << 16;
    registers[XE_GPU_REG_RB_COPY_DEST_INFO] = 2 | uint32_t(xenos::TextureFormat::k_8_8_8_8) << 7;
    registers[XE_GPU_REG_RB_DEPTH_CLEAR] = clear_value;
    registers[XE_GPU_REG_RB_COLOR_CLEAR] = clear_value;
    registers[XE_GPU_REG_RB_COLOR_CLEAR_LO] = clear_value;
    Vertices(rect);
    CHECK(processor.IssueCopy(), "IssueCopy base %u depth %d", base_tile, depth);
  }

  void Finish() {
    CHECK(processor.EndSubmission(false), "EndSubmission");
    CHECK(processor.AwaitAllQueueOperationsCompletion(), "device lost");
  }

  // Runs a transfer outside the plugin, with the queue idle.
  template <typename Record>
  std::vector<uint32_t> Read(size_t bytes, Record&& record) {
    const ui::vulkan::VulkanDevice* const device = processor.GetVulkanDevice();
    const auto& dfn = device->functions();
    const VkDevice handle = device->device();
    VkBuffer buffer = VK_NULL_HANDLE;
    VkDeviceMemory backing = VK_NULL_HANDLE;
    CHECK(ui::vulkan::util::CreateDedicatedAllocationBuffer(
              device, bytes, VK_BUFFER_USAGE_TRANSFER_DST_BIT,
              ui::vulkan::util::MemoryPurpose::kReadback, buffer, backing),
          "readback buffer");
    VkCommandPoolCreateInfo pool_info{VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO};
    pool_info.queueFamilyIndex = device->queue_family_graphics_compute();
    VkCommandPool pool;
    CHECK(dfn.vkCreateCommandPool(handle, &pool_info, nullptr, &pool) == VK_SUCCESS, "pool");
    VkCommandBufferAllocateInfo allocate{VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO};
    allocate.commandPool = pool;
    allocate.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
    allocate.commandBufferCount = 1;
    VkCommandBuffer commands;
    CHECK(dfn.vkAllocateCommandBuffers(handle, &allocate, &commands) == VK_SUCCESS, "commands");
    VkCommandBufferBeginInfo begin{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
    begin.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
    dfn.vkBeginCommandBuffer(commands, &begin);
    record(dfn, commands, buffer);
    dfn.vkEndCommandBuffer(commands);
    VkSubmitInfo submit{VK_STRUCTURE_TYPE_SUBMIT_INFO};
    submit.commandBufferCount = 1;
    submit.pCommandBuffers = &commands;
    {
      auto queue = const_cast<ui::vulkan::VulkanDevice*>(device)->AcquireQueue(
          device->queue_family_graphics_compute(), 0);
      CHECK(dfn.vkQueueSubmit(queue.queue(), 1, &submit, VK_NULL_HANDLE) == VK_SUCCESS, "submit");
      CHECK(dfn.vkQueueWaitIdle(queue.queue()) == VK_SUCCESS, "wait");
    }
    void* mapping = nullptr;
    CHECK(dfn.vkMapMemory(handle, backing, 0, VK_WHOLE_SIZE, 0, &mapping) == VK_SUCCESS, "map");
    std::vector<uint32_t> result(bytes / 4);
    std::memcpy(result.data(), mapping, bytes);
    dfn.vkUnmapMemory(handle, backing);
    dfn.vkDestroyBuffer(handle, buffer, nullptr);
    dfn.vkFreeMemory(handle, backing, nullptr);
    dfn.vkDestroyCommandPool(handle, pool, nullptr);
    return result;
  }
};

int main(int argc, char** argv) {
  CHECK(argc == 4, "usage: width height single|console");
  const uint32_t width = std::atoi(argv[1]), height = std::atoi(argv[2]);
  const bool single = std::string(argv[3]) == "single";
  const auto set = [](const char* name, const std::string& value) {
    CHECK(rex::cvar::SetFlagByName(name, value), "flag %s", name);
  };
  set("fnr3_canvas_width", single ? argv[1] : "0");
  set("fnr3_canvas_height", single ? argv[2] : "0");
  set("render_target_path_vulkan", "fbo");

  const canvas::NativeCanvas& active = FNR3NativeCanvas();
  CHECK(active.Enabled() == single, "canvas flags");
  const canvas::NativeCanvas size{width, height};

  auto memory = std::make_unique<memory::Memory>();
  CHECK(memory->Initialize(), "guest memory");
  auto system = std::make_unique<HeadlessSystem>();
  system->Open(memory.get());
  auto processor = std::make_unique<VulkanCommandProcessor>(system.get(), nullptr);
  CHECK(processor->SetupContext(), "SetupContext");

  Probe probe{*processor, *memory, width, size.SurfaceHeight(), size.PitchTiles() * 80,
              system->register_file()->values};
  probe.vertices = 0x1000000;
  CHECK(memory->LookupHeapByType(true, 4096)->AllocFixed(
            0xE0000000u + probe.vertices - 0x1000, 0x2000, 0x1000,
            memory::kMemoryAllocationReserve | memory::kMemoryAllocationCommit,
            memory::kMemoryProtectRead | memory::kMemoryProtectWrite),
        "vertex memory");

  // Bands as the title splits them, or one covering the canvas.
  uint32_t bands = 1, rows = size.SurfaceHeight();
  if (!single) {
    for (; 3 * size.PitchTiles() * (rows * 2 / 16) > 2048; ++bands)
      rows = canvas::Align((height + bands) / (bands + 1), 32);
    bands = (height + rows - 1) / rows;
  }
  const uint32_t surface = size.PitchTiles() * (rows * 2 / 16);
  const uint32_t bases[3] = {0, 2 * surface, surface};  // Two colors and depth.
  const uint32_t plane_bytes = canvas::Align(probe.pitch, 32) * size.SurfaceHeight() * 4;
  uint32_t planes[3], handles[3];
  for (uint32_t i = 0; i < 3; ++i) {
    handles[i] = 0x2000 + i;
    planes[i] = single ? canvas::RegisterPlane(g_bridge, active, handles[i]) << 12
                       : 0x4000000 + i * canvas::Align(plane_bytes, 1 << 20);
    if (!single) handles[i] = planes[i] >> 12;
  }

  // Every cell has its own value. Neither side is a multiple of an EDRAM tile
  // times a power of two, and the last cells reach the last tile.
  const uint32_t columns = 10, lines = 8;
  const auto value = [&](uint32_t plane, uint32_t x, uint32_t y) -> uint32_t {
    const uint32_t cell_width = canvas::Align(probe.pitch / columns, 8), cell_height = 32;
    const uint32_t cell = y / (canvas::Align(probe.height / lines, cell_height)) * columns +
                          std::min(x / cell_width, columns - 1);
    return plane == 2 ? (cell + 1) << 17 | (cell * 3 + 5)  // 24-bit depth, 8-bit stencil.
                      : (0xFF - cell) << 24 | (cell * 7 + plane * 50) % 256 << 16 | cell << 8 |
                            (plane + 1) * 60;
  };
  const uint32_t cell_width = canvas::Align(probe.pitch / columns, 8);
  const uint32_t cell_height = canvas::Align(probe.height / lines, 32);
  for (uint32_t band = 0; band < bands; ++band) {
    const uint32_t first = band * rows, last = std::min(first + rows, probe.height);
    const uint32_t offset = texture_util::GetTiledOffset2D(0, int32_t(first), probe.pitch, 2);
    for (uint32_t plane = 0; plane < 3; ++plane) {
      for (uint32_t y = first; y < last;) {
        const uint32_t bottom = std::min(last, (y / cell_height + 1) * cell_height);
        for (uint32_t column = 0; column < columns; ++column) {
          const uint32_t x = column * cell_width;
          const uint32_t right = column + 1 == columns ? probe.pitch : x + cell_width;
          if (x >= probe.pitch) break;
          // The copy that precedes the clear only moves what the band had.
          probe.Copy({x, y - first, right, bottom - first}, bases[plane], plane == 2,
                     planes[plane] + offset, true, value(plane, x, y));
        }
        y = bottom;
      }
    }
    // As the title, whole; also in horizontal strips and in two halves.
    const uint32_t band_rows = last - first, half = canvas::Align(probe.pitch / 2, 32);
    probe.Copy({0, 0, probe.pitch, band_rows}, bases[0], false, planes[0] + offset, false, 0);
    for (uint32_t y = 0; y < band_rows; y += 96)
      probe.Copy({0, y, probe.pitch, std::min(y + 96, band_rows)}, bases[1], false, planes[1] + offset, false, 0);
    probe.Copy({half, 0, probe.pitch, band_rows}, bases[2], true, planes[2] + offset, false, 0);
    probe.Copy({0, 0, half, band_rows}, bases[2], true, planes[2] + offset, false, 0);
  }

  // The plugin samples a plane by the address the title knows.
  auto& fetch = *reinterpret_cast<xenos::xe_gpu_texture_fetch_t*>(
      &probe.registers[XE_GPU_REG_SHADER_CONSTANT_FETCH_00_0 + 6]);
  std::memset(&fetch, 0, sizeof(fetch));
  fetch.type = xenos::FetchConstantType::kTexture;
  fetch.pitch = canvas::Align(probe.pitch, 32) >> 5;
  fetch.tiled = 1;
  fetch.format = xenos::TextureFormat::k_8_8_8_8;
  fetch.endianness = xenos::Endian::k8in32;
  fetch.base_address = handles[0];
  fetch.size_2d.width = width - 1;
  fetch.size_2d.height = height - 1;
  fetch.swizzle = xenos::XE_GPU_TEXTURE_SWIZZLE_RGBA;
  fetch.dimension = xenos::DataDimension::k2DOrStacked;
  CHECK(processor->BeginSubmission(true), "BeginSubmission");
  processor->texture_cache_->TextureFetchConstantWritten(1);
  processor->texture_cache_->RequestTextures(1 << 1);
  const auto* binding = processor->texture_cache_->GetValidTextureBinding(1);
  CHECK(binding && binding->texture, "no texture for the plane");
  CHECK(binding->key.base_page == planes[0] >> 12, "texture page %05X instead of %05X",
        uint32_t(binding->key.base_page), planes[0] >> 12);
  const VkImage image = static_cast<VulkanTextureCache::VulkanTexture*>(binding->texture)->image();
  processor->SubmitBarriers(true);
  probe.Finish();
  const auto plane_data = [&](uint32_t address) {
    return probe.Read(plane_bytes, [&](const auto& dfn, VkCommandBuffer commands, VkBuffer to) {
      const VkBufferCopy region{address, 0, plane_bytes};
      dfn.vkCmdCopyBuffer(commands, processor->shared_memory_->buffer(), to, 1, &region);
    });
  };

  for (uint32_t plane = 0; plane < 3; ++plane) {
    const auto data = plane_data(planes[plane]);
    for (uint32_t y = 0; y < height; ++y) {
      for (uint32_t x = 0; x < width; ++x) {
        const uint32_t at = uint32_t(texture_util::GetTiledOffset2D(int32_t(x), int32_t(y), probe.pitch, 2));
        CHECK(at + 4 <= plane_bytes, "offset %u", at);
        const uint32_t got = __builtin_bswap32(data[at / 4]);
        CHECK(got == value(plane, x, y), "plane %u pixel %u,%u: %08X instead of %08X", plane, x, y,
              got, value(plane, x, y));
      }
    }
  }
  const auto texels = probe.Read(size_t(width) * height * 4, [&](const auto& dfn, VkCommandBuffer commands, VkBuffer to) {
    VkImageMemoryBarrier barrier{VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER};
    barrier.srcAccessMask = VK_ACCESS_SHADER_READ_BIT;
    barrier.dstAccessMask = VK_ACCESS_TRANSFER_READ_BIT;
    barrier.oldLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
    barrier.newLayout = VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL;
    barrier.srcQueueFamilyIndex = barrier.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    barrier.image = image;
    barrier.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
    dfn.vkCmdPipelineBarrier(commands, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT,
                             0, 0, nullptr, 0, nullptr, 1, &barrier);
    VkBufferImageCopy region{};
    region.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
    region.imageExtent = {width, height, 1};
    dfn.vkCmdCopyImageToBuffer(commands, image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, to, 1, &region);
  });
  for (uint32_t y = 0; y < height; ++y) {
    for (uint32_t x = 0; x < width; ++x) {
      CHECK(texels[size_t(y) * width + x] == value(0, x, y), "texel %u,%u: %08X instead of %08X", x, y,
            texels[size_t(y) * width + x], value(0, x, y));
    }
  }
  // The same tiles as another surface: without antialiasing, with half the pitch
  // and from a later base. The resolve alone reads the original target; clearing
  // eight columns moves the ownership of the other ones to a new target.
  uint32_t transfers = 0;
  if (single) {
    const uint32_t pitch_tiles = size.PitchTiles(), narrow = pitch_tiles / 2, tile_rows = 64, skipped = 5;
    const uint32_t first_tile = surface - tile_rows * narrow - skipped;  // Up to the end.
    const uint32_t target = canvas::RegisterPlane(g_bridge, active, 0x2003) << 12;
    Probe other = probe;
    other.pitch = narrow * 80, other.samples = 0;
    const struct {
      uint32_t plane;
      bool depth, clear;
    } uses[] = {{0, false, false}, {0, false, true}, {1, true, false}, {1, true, true}, {2, false, false}, {2, false, true}};
    for (const auto& use : uses) {
      const uint32_t base = bases[use.plane] + first_tile, clear = 0x12345678;
      CHECK(processor->BeginSubmission(true), "BeginSubmission");
      if (use.clear) other.Copy({0, 0, 8, tile_rows * 16}, base, use.depth, target, true, clear);
      other.Copy({0, 0, other.pitch, tile_rows * 16}, base, use.depth, target, false, 0);
      other.Finish();
      const auto data = plane_data(target);
      // The halves of a depth tile are swapped with respect to a color one.
      const uint32_t swapped = use.depth != (use.plane == 2) ? 40 : 0;
      for (uint32_t y = 0; y < tile_rows * 16; ++y) {
        for (uint32_t x = 0; x < other.pitch; ++x) {
          const uint32_t tile = first_tile + y / 16 * narrow + x / 80;
          const uint32_t wanted = use.clear && x < 8 ? clear
              : value(use.plane, tile % pitch_tiles * 80 + (x + swapped) % 80, (tile / pitch_tiles * 16 + y % 16) / 2);
          const uint32_t at = uint32_t(texture_util::GetTiledOffset2D(int32_t(x), int32_t(y), other.pitch, 2));
          const uint32_t got = __builtin_bswap32(data[at / 4]);
          // Writing a 24-bit depth from a shader rounds its last bit.
          const bool rounded = use.depth && use.clear && (got & 0xFF) == (wanted & 0xFF) &&
                               std::abs(int(got >> 8) - int(wanted >> 8)) <= 1;
          CHECK(got == wanted || rounded, "plane %u as %s%s, pixel %u,%u: %08X instead of %08X", use.plane,
                use.depth ? "depth" : "color", use.clear ? " after a transfer" : "", x, y, got, wanted);
        }
      }
      transfers += use.clear;
    }
  }
  std::printf("%ux%u %s: %u band(s), 3 surfaces %ux%u of %u tiles, planes at %08X %08X %08X, %u transfers, all pixels equal\n",
              width, height, argv[3], bands, probe.pitch, rows, surface, planes[0], planes[1], planes[2], transfers);
  std::fflush(stdout);
  // The plugin is not meant to be torn down without a kernel.
  std::_Exit(0);
}
