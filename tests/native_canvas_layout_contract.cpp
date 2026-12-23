// Runs the title's own band layout, surface allocator, BeginTiling, viewport,
// scissor and resolve code for every preset, with the port hooks. No game, GPU
// or window. Project work: djultra64. Usage: contract PRESET single|console
// guest_functions.inc holds private generated code extracted by the test runner.
#include "generated/default/fnr3_init.h"
#include "port_graphics.h"
#include "port_resolution.h"
#include <rex/cvar.h>
#include <sys/mman.h>
#include <bit>
#include <cstdio>
#include <cstring>
#include <span>
#include <string>
#include <vector>
#define CHECK(expr) do { if (!(expr)) { std::fprintf(stderr, "line %d: %s\n", __LINE__, #expr); std::abort(); } } while (false)
namespace canvas = fnr3::port::canvas;

extern "C" canvas::PlaneBridge* Fnr3GetPlaneBridge();
// Defined by port_graphics.cpp and by the GPU plugin in the port.
REXCVAR_DEFINE_STRING(fnr3_resolution, "720p", "Port/Video", "Resolution");
REXCVAR_DEFINE_INT32(fnr3_canvas_width, 0, "GPU", "Canvas width");
REXCVAR_DEFINE_INT32(fnr3_canvas_height, 0, "GPU", "Canvas height");

namespace {
constexpr uint32_t kLayout = 0x8280F140, kDevice = 0x40000000, kCommands = 0x41000000,
                   kVertices = 0x42000000, kStack = 0x43000000, kHeap = 0x44000000,
                   kPost = 0x45000000, kPhysical = 0xC3000000;
constexpr uint32_t kColorFormat = 0x18280186, kDepthFormat = 0x2D200196, kFrontFormat = 0x28280106;
uint8_t* memory;
uint32_t heap_end = kHeap, physical_end = kPhysical;
std::vector<uint32_t> physical_sizes, clear_rect;
struct Resolve { uint32_t base, pitch, height, control, first_word; float left, top, right, bottom; };
std::vector<Resolve> resolves;
std::vector<uint32_t> band_masks;
uint32_t Read(uint32_t a) { uint8_t* base = memory; return REX_LOAD_U32(a); }
void Write(uint32_t a, uint32_t v) { uint8_t* base = memory; REX_STORE_U32(a, v); }
float ReadFloat(uint32_t a) { return std::bit_cast<float>(Read(a)); }
void Resource(uint32_t slot) { for (int i = 0; i < 20; ++i) Write(slot + 4 * i, 0); }
}  // namespace

#undef REX_CALL_INDIRECT_FUNC
#define REX_CALL_INDIRECT_FUNC(a) std::abort()
#define STUB(name) extern "C" void name([[maybe_unused]] PPCContext& __restrict ctx, [[maybe_unused]] uint8_t* base)
// Allocators, reference counts and state emission outside the subject.
STUB(sub_8226D7E8) {
  physical_sizes.push_back(ctx.r4.u32);
  ctx.r3.u64 = physical_end;
  physical_end += (ctx.r4.u32 + 4095) & ~4095u;
}
STUB(sub_8251D100) {
  for (uint32_t i = 0; i < ctx.r3.u32; i += 4) Write(heap_end + i, 0);
  ctx.r3.u64 = heap_end;
  heap_end += 128;
}
STUB(sub_8251B588) { ctx.r3.u64 = 0; }
STUB(sub_8226D988) {} STUB(sub_8251D198) {} STUB(sub_82378DA0) {} STUB(sub_82378D38) {}
STUB(sub_826DE928) {} STUB(sub_826DEA40) {} STUB(sub_826DC150) {} STUB(sub_823868C8) {}
STUB(sub_82372D30) {} STUB(sub_82382E08) {} STUB(sub_8237C288) {} STUB(sub_8237BDE8) {}
STUB(sub_8237AAD0) {} STUB(sub_82373268) {}
STUB(sub_826D6920) { std::abort(); } STUB(sub_8237DD38) { std::abort(); }
STUB(sub_8237DC00) { std::abort(); } STUB(sub_8277E754) { std::abort(); }
STUB(sub_8277E764) { std::abort(); } STUB(sub_8237A6B8) { std::abort(); }
STUB(sub_8236ECD0) { std::abort(); } STUB(sub_823798A0) { std::abort(); }
STUB(sub_82379358) { std::abort(); }
STUB(sub_826FC370) { for (uint32_t i = 0; i < ctx.r5.u32; ++i) memory[ctx.r3.u32 + i] = 0; }
STUB(sub_8237B638) {
  clear_rect.clear();
  for (int i = 0; i < 4; ++i) clear_rect.push_back(Read(ctx.r5.u32 + 4 * i));
}
STUB(sub_8237C370) {  // the shadow RB_COPY registers are complete here
  resolves.push_back({Read(kDevice + 11868), Read(kDevice + 11872) & 0x3FFF,
                      Read(kDevice + 11872) >> 16, Read(kDevice + 11864), Read(kDevice)});
  ctx.r3.u64 = ctx.r4.u64;
}
STUB(sub_82379DC8) { ctx.r3.u64 = kVertices + uint32_t(resolves.size()) * 32; }
#define ORIGINAL(name) STUB(__imp__##name) { std::abort(); }
ORIGINAL(sub_82269790) ORIGINAL(sub_8226DAE0) ORIGINAL(sub_8226DEB0) ORIGINAL(sub_8251B4F8)
ORIGINAL(sub_821D51C8) ORIGINAL(sub_82237568)
#include "guest_functions.inc"

// Movie screen. The title's own steps in sub_82233578 between the surface and
// the position, 0x822337A8..822337F4 and 0x82233CE0..82233E4C, on the same
// offsets: the viewport height comes back from the surface header.
namespace {
constexpr uint32_t kMovie = 0x47000000, kPlayer = kMovie + 0x100, kScreen = kMovie + 0x200,
                   kRenderer = kMovie + 0x300, kQuad = kMovie + 0x400, kMethods = kMovie + 0x500;
template <uint32_t offset> void MovieSetter(PPCContext& __restrict ctx, uint8_t*) { Write(ctx.r3.u32 + offset, std::bit_cast<uint32_t>(float(ctx.f1.f64))); }
}  // namespace
STUB(__imp__sub_82233578) {
  const uint32_t size = Read(Read(ctx.r3.u32 + 76) + 24);
  const uint32_t width = (size & 0x1FFF) + 1, height = (size >> 13 & 0x1FFF) + 1;
  Write(kScreen + 128, width);
  Write(kScreen + 132, height);
  const float x = (float(width) - float(Read(kPlayer + 96))) * .5f, y = (float(height) - float(Read(kPlayer + 100))) * .5f;
  Write(kPlayer + 76, std::bit_cast<uint32_t>(x)); Write(kPlayer + 80, std::bit_cast<uint32_t>(y));
  Write(kQuad + 60, std::bit_cast<uint32_t>(x)); Write(kQuad + 64, std::bit_cast<uint32_t>(y));
  for (uint32_t offset : {72u, 76u}) Write(kQuad + offset, std::bit_cast<uint32_t>(1.f));
  ctx.r3.u64 = 1;
}

namespace {
struct Rect { uint32_t left, top, right, bottom; };
PPCContext Context() { PPCContext ctx{}; ctx.r1.u64 = kStack; return ctx; }
std::vector<Rect> Bands() {
  std::vector<Rect> result;
  for (uint32_t i = 0; i < Read(kLayout + 128); ++i) {
    const uint32_t at = kLayout + 132 + 16 * i;
    result.push_back({Read(at), Read(at + 4), Read(at + 8), Read(at + 12)});
  }
  return result;
}
uint32_t Allocate(uint32_t width, uint32_t height, uint32_t kind, uint32_t format, uint32_t lr) {
  const uint32_t storage = heap_end;
  heap_end += 128;
  Resource(storage);
  Write(kStack + 0x800, storage); Write(kStack + 0x804, 0);
  auto ctx = Context();
  ctx.r3.u64 = kStack + 0x800; ctx.r4.u64 = width; ctx.r5.u64 = height; ctx.r6.u64 = 1;
  ctx.r7.u64 = kind; ctx.r8.u64 = format; ctx.lr = lr;
  sub_8223FC40(ctx, memory);
  CHECK(ctx.r3.u32 == storage);
  return storage;
}
struct Surface { uint32_t pitch, msaa, base, width, height, bytes; };
Surface ReadSurface(uint32_t s) {
  const uint32_t info = Read(s + 48), size = Read(s + 24);
  return {info & 0x3FFF, info >> 16 & 3, Read(s + 52) & 0xFFFF, (size & 0x1FFF) + 1,
          (size >> 13 & 0x1FFF) + 1, Read(s + 40)};
}
// Same tiled offsets as the hardware uses for whole 32x32 blocks.
uint32_t TiledOffset(uint32_t x, uint32_t y, uint32_t pitch) { return (y * pitch + x * 32) * 4; }
struct Expected { const char* id; uint32_t width, height, bands, band_height, tiles; };
// Independent of the policy header on purpose. Tiles are one 32bpp 2x surface.
constexpr Expected kSingle[] = {{"720p", 1280, 720, 1, 736, 1472}, {"1080p", 1920, 1080, 1, 1088, 3264},
                                {"1440p", 2560, 1440, 1, 1440, 5760}, {"2160p", 3840, 2160, 1, 2176, 13056}};
constexpr Expected kConsole[] = {{"720p", 1280, 720, 3, 256, 512}, {"1080p", 1920, 1080, 5, 224, 672}};
}  // namespace

int main(int argc, char** argv) {
  CHECK(argc == 3);
  const std::string id = argv[1];
  const bool single = std::string(argv[2]) == "single";
  const Expected* expected = nullptr;
  for (const auto& e : single ? std::span<const Expected>(kSingle) : kConsole) if (id == e.id) expected = &e;
  CHECK(expected);
  const uint32_t width = expected->width, height = expected->height, tiles = expected->tiles;
  // The flags the port sets for this preset, except the layout under test.
  CHECK(rex::cvar::SetFlagByName("fnr3_resolution", id));
  CHECK(rex::cvar::SetFlagByName("fnr3_canvas_width", std::to_string(single ? width : 0)));
  CHECK(rex::cvar::SetFlagByName("fnr3_canvas_height", std::to_string(single ? height : 0)));
  memory = static_cast<uint8_t*>(mmap(nullptr, 0x100010000ull, PROT_READ | PROT_WRITE,
                                      MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE, -1, 0));
  CHECK(memory != MAP_FAILED);
  // Constants of the title used by these functions: 0, 1/2 and 1, bits per
  // pixel of the 8888 and 24_8 formats, default viewport and scissor.
  Write(0x8204D954, std::bit_cast<uint32_t>(.5f)); Write(0x820BBFCC, 0); Write(0x820BBFD4, std::bit_cast<uint32_t>(1.f));
  Write(0x820B4DB8 + 2 * 6, 0x00200020); Write(0x820B4DB8 + 2 * 22, 0x00200020);
  Write(0x820B4E40, 8192); Write(0x820B4E44, 8192); Write(0x820B4E4C, std::bit_cast<uint32_t>(1.f));
  Write(0x820B4E58, 8192); Write(0x820B4E5C, 8192);
  memory[0x827BF64B] = 1;  // allocator ready
  Write(0x82842B54, std::bit_cast<uint32_t>(float(width))); Write(0x82842B58, std::bit_cast<uint32_t>(float(height)));
  Write(0x827A9A98, kHeap); Write(0x827A9A94, kHeap + 128); heap_end += 256;  // color and depth storage
  Write(kDevice, kCommands); Write(kDevice + 8, kCommands + 0x400000); Write(kDevice + 12960, 0);
  Write(kLayout + 4, kDevice);
  Write(kLayout + 20, width); Write(kLayout + 24, height); Write(kLayout + 28, kColorFormat);
  Write(kLayout + 36, width); Write(kLayout + 40, height); Write(kLayout + 44, kFrontFormat);
  Write(kLayout + 48, 1); Write(kLayout + 56, kDepthFormat);

  auto check_layout = [&](uint32_t count, uint32_t band_height, uint32_t tiles) -> uint32_t {
    const auto bands = Bands();
    CHECK(bands.size() == count);
    uint32_t top = 0;
    for (const auto& band : bands) {
      CHECK(band.left == 0 && band.right == width && band.top == top && !(band.top % 32));
      CHECK(band.bottom - band.top <= band_height);
      top = band.bottom;
    }
    CHECK(top == height);  // Bands cover the canvas once, nothing else.
    const auto color = ReadSurface(Read(kLayout + 8)), depth = ReadSurface(Read(kLayout + 12));
    for (const auto& s : {color, depth}) {
      CHECK(s.pitch == width && s.msaa == 1);
      CHECK(s.width == width && s.height == band_height);
      CHECK(s.bytes == tiles * 5120);
    }
    if (3 * tiles > (single ? 65536u : 2048u)) return color.base;
    // Second color surface of the renderer, sized from the first rectangle.
    const uint32_t second = Allocate(width, bands[0].bottom, 0x02000001, kColorFormat, 0x82249700);
    const auto extra = ReadSurface(second);
    CHECK(extra.height == band_height && extra.bytes == tiles * 5120);
    // The three live together, inside the address space of the layout.
    const uint32_t bases[] = {color.base, depth.base, extra.base};
    for (int i = 0; i < 3; ++i) {
      CHECK(bases[i] + tiles <= (single ? 3 * tiles : 2048u));
      for (int j = 0; j < i; ++j) CHECK(bases[i] >= bases[j] + tiles || bases[j] >= bases[i] + tiles);
    }
    return color.base;
  };
  // Boot layout. Eight rectangles are all the table holds before scene state.
  CHECK(expected->bands <= fnr3::port::kEngineBandRects);
  {
    auto ctx = Context(); sub_822C21A8(ctx, memory);
    CHECK(check_layout(expected->bands, expected->band_height, tiles) == 0);
    CHECK(Read(0x82842A94) == (single ? 0 : 3 * tiles));
    // A temporary surface above them, then its release: the base survives the
    // header and the pointer returns to it.
    const uint32_t temporary = Allocate(320, 180, 1, kColorFormat, 0x82000000);
    const uint32_t temporary_tiles = 4 * 12;
    const uint32_t at = single || 3 * tiles + temporary_tiles <= 2048 ? 3 * tiles : 0;
    CHECK(ReadSurface(temporary).base == at && Read(0x82842A94) == at + temporary_tiles);
    auto release = Context(); release.r3.u64 = temporary; sub_8223FED8(release, memory);
    CHECK(Read(0x82842A94) == at);
    // The videos draw into a surface of the canvas without antialiasing. The
    // original pointer returns to tile 0, over the scene.
    const uint32_t video = Allocate(width, height, 1, kColorFormat, 0x82000000);
    const auto movie = ReadSurface(video);
    const uint32_t movie_tiles = width / 80 * ((height + 15) / 16);
    CHECK(movie.msaa == 0 && movie.bytes == movie_tiles * 5120);
    // The padding rows belong to the scene. Here they would shift the picture:
    // the title centers the video in the height it reads back from the header.
    CHECK(movie.width == width && movie.height == height);
    if (single) CHECK(movie.base == (movie_tiles <= 2048 ? 3 * tiles : 3 * tiles + 2048));
    else CHECK(movie.base == 0);
    // A 1280x720 video fills the canvas from its first row to the last.
    Write(kMovie + 24, kPlayer); Write(kMovie + 76, video); Write(kMovie + 80, kScreen);
    Write(kPlayer + 96, 1280); Write(kPlayer + 100, 720); Write(kPlayer + 148, kRenderer); Write(kPlayer + 176, 2);
    Write(kRenderer + 4, kQuad); Write(kRenderer + 76, 1); Write(kQuad, kMethods);
    PPCFunc* const setters[] = {MovieSetter<60>, MovieSetter<64>, MovieSetter<72>, MovieSetter<76>};
    for (uint32_t i = 0; i < 4; ++i) {
      const uint32_t address = 0x82600000 + 16 * i, slots[] = {20, 24, 44, 48};
      Write(kMethods + slots[i], address);
      REX_LOOKUP_FUNC(memory, address) = setters[i];
    }
    { auto screen = Context(); screen.r3.u64 = kMovie; sub_82233578(screen, memory); }
    CHECK(ReadFloat(kQuad + 60) == 0 && ReadFloat(kQuad + 64) == 0);
    CHECK(ReadFloat(kPlayer + 76) == 0 && ReadFloat(kPlayer + 80) == 0);
    CHECK(ReadFloat(kQuad + 72) * 1280 == float(width) && ReadFloat(kQuad + 76) * 720 == float(height));
    std::printf("video %ux%u at %g,%g\n", movie.width, movie.height, ReadFloat(kQuad + 60), ReadFloat(kQuad + 64));
    auto end = Context(); end.r3.u64 = video; sub_8223FED8(end, memory);
    CHECK(Read(0x82842A94) == (single ? 3 * tiles : 0));
  }
  const auto bands = Bands();
  // Layout with the front buffers. It replaces the first one, whose tiles the
  // title does not recover: the new surfaces continue and then wrap. Its
  // console rule counts two surfaces instead of three.
  {
    physical_sizes.clear();
    auto ctx = Context(); sub_826DD288(ctx, memory);
    if (single) check_layout(1, expected->band_height, tiles);
    else if (width == 1280) check_layout(2, 384, 768);
    else check_layout(4, 288, 864);
    CHECK(Read(0x827B0000 - 25968) == 2);  // two front buffers, as on the console
    CHECK(physical_sizes.size() == 2);
  }
  std::vector<uint32_t> planes{Read(kLayout + 16), 0x8280F000 + 80};
  CHECK(planes[0] == 0x8280F000);
  for (int i = 0; i < 6; ++i) {
    planes.push_back(Allocate(width, height, 8, i < 4 ? kColorFormat : kDepthFormat,
                              i < 4 ? 0x822495D4 : 0x82249668));
  }
  const uint32_t plane_bytes = width * ((height + 31) & ~31u) * 4;
  std::vector<uint32_t> destinations;  // physical, as the GPU sees them
  for (uint32_t plane : planes) {
    const uint32_t address = Read(plane + 20) & ~0xFFFu, page = canvas::PhysicalPage(address);
    const uint32_t gpu = canvas::TranslatePlanePage(Fnr3GetPlaneBridge(), page) << 12;
    // The header keeps the real dimensions: only its storage is a handle.
    const auto size = ReadSurface(plane);
    CHECK(size.width == width && size.height == height);
    if (single) CHECK(gpu >= 0x20000000 && uint64_t(gpu) + plane_bytes <= 0x40000000);
    else CHECK(gpu == page << 12 && gpu < 0x20000000);
    for (uint32_t other : destinations) CHECK(gpu >= other + plane_bytes || other >= gpu + plane_bytes);
    destinations.push_back(gpu);
  }
  CHECK(physical_sizes.size() == 8);
  for (uint32_t bytes : physical_sizes) CHECK(bytes == (single ? 4096u : plane_bytes));
  // Any other texture of the same size keeps its guest memory.
  Allocate(width, height, 8, kColorFormat, 0x82000000);
  CHECK(physical_sizes.back() == plane_bytes);

  // The scene uses the boot layout.
  if (!single) { auto ctx = Context(); sub_822C21A8(ctx, memory); }
  // BeginTiling.
  Write(kDevice + 12536, Read(kLayout + 8)); Write(kDevice + 12552, Read(kLayout + 12));
  {
    auto ctx = Context();
    ctx.r3.u64 = kDevice; ctx.r5.u64 = Read(kLayout + 128); ctx.r6.u64 = kLayout + 132; ctx.f1.f64 = 1;
    Write(kDevice + 13556 + 8, 0x46000000); Write(kDevice + 13556 + 12, 0x46001000);
    sub_8237D350(ctx, memory);
    Write(kLayout + 124, 1);
  }
  // The clear covers one whole surface and never more.
  CHECK((clear_rect == std::vector<uint32_t>{0, 0, width, expected->band_height}));
  // The full viewport is the canvas, not the padded surface.
  const uint32_t before = Read(kDevice);
  { auto ctx = Context(); ctx.r3.u64 = kDevice; ctx.r4.u64 = 0x820B4E38; sub_823729C8(ctx, memory); }
  CHECK(Read(kDevice + 12808) == 0 && Read(kDevice + 12812) == 0);
  CHECK(Read(kDevice + 12816) == width && Read(kDevice + 12820) == height);
  CHECK(ReadFloat(kDevice + 11592) == width / 2.f && ReadFloat(kDevice + 11596) == width / 2.f);
  CHECK(ReadFloat(kDevice + 11600) == height / -2.f && ReadFloat(kDevice + 11604) == height / 2.f);
  // Per band: predicate, window offset and scissor.
  uint32_t scissors = 0;
  for (uint32_t a = before + 4; a <= Read(kDevice); a += 4) {
    if (Read(a) != 0xC0032D01) continue;
    const auto band = Bands().at(scissors);
    CHECK(Read(a - 8) == 3u << 2 * scissors);
    CHECK(Read(a + 4) == 0x00040080);  // PA_SC_WINDOW_OFFSET and the scissor
    CHECK(Read(a + 8) == ((0u - band.top) & 0x7FFF) << 16);
    CHECK(Read(a + 12) == (band.top << 16 | band.left) && Read(a + 16) == (band.bottom << 16 | band.right));
    ++scissors;
  }
  CHECK(scissors == expected->bands);

  // The three scene resolves of the renderer: resolved color, depth, color.
  for (uint32_t offset : {368u, 376u, 392u}) Write(kPost + offset, planes[2 + (offset - 368) / 8 % 4]);
  Write(kPost + 368, planes[2]); Write(kPost + 376, planes[3]); Write(kPost + 392, planes[5]);
  Write(kPost + 396, planes[4]); Write(kPost + 372, planes[6]); Write(kPost + 380, planes[7]);
  Write(kDevice + 12540, 0);
  const uint32_t start = Read(kDevice);
  { auto ctx = Context(); ctx.r3.u64 = kPost; sub_8224B900(ctx, memory); }
  CHECK(resolves.size() == 3 * expected->bands);
  for (size_t i = 0; i < resolves.size(); ++i) {
    const auto& r = resolves[i];
    const auto& band = bands[i / 3];
    const float half = 0;  // pixel centers follow the title's own setting
    const uint32_t vertices = kVertices + uint32_t(i + 1) * 32;
    const float left = ReadFloat(vertices), bottom = ReadFloat(vertices + 4),
                top = ReadFloat(vertices + 12), right = ReadFloat(vertices + 16);
    CHECK(right - left == float(band.right - band.left) && bottom - top == float(band.bottom - band.top));
    CHECK(left <= half && left >= -.5f && top - left == float(band.top));
    CHECK(r.pitch == width && r.height == height - band.top);
    // The title swaps its double set first, then resolves color, depth, color.
    const uint32_t target = destinations[i % 3 == 0 ? 4 : i % 3 == 1 ? 7 : 3];
    CHECK(r.base == target);
  }
  // Predicated destinations of each band: together they cover the plane once.
  uint32_t seen = 0;
  for (uint32_t a = start + 4; a <= Read(kDevice); a += 4) {
    if (Read(a) != 0xC0012D01 || Read(a + 4) != 0x00040319) continue;
    const uint32_t resolve = seen / expected->bands, band = seen % expected->bands;
    CHECK(Read(a + 8) == resolves[resolve].base + TiledOffset(0, bands[band].top, width));
    ++seen;
  }
  CHECK(seen == 3 * expected->bands * expected->bands);

  // Released planes return their slot.
  if (single) {
    CHECK(Fnr3GetPlaneBridge()->active == 8);
    for (uint32_t plane : planes) { auto ctx = Context(); ctx.r3.u64 = plane; sub_8223FED8(ctx, memory); }
  }
  CHECK(Fnr3GetPlaneBridge()->active == 0);
  std::printf("%s %s: %u band(s), 3 surfaces %ux%u of %u tiles, viewport %ux%u, %zu resolves, planes %s\n",
              id.c_str(), argv[2], expected->bands, width, expected->band_height, tiles, width, height,
              resolves.size(), single ? "in the GPU window" : "in guest memory");
}
