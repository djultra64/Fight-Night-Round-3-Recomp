// Coherent native guest canvas, allocator ownership and UI. Work: djultra64.
#include "generated/default/fnr3_init.h"
#include "port_resolution.h"
#include "port_graphics.h"
#include <rex/cvar.h>
#include <rex/logging.h>
#include <algorithm>
#include <array>
#include <bit>
namespace {
const fnr3::port::Resolution& ActiveCanvas() {
  static const auto selected=[] {
    const auto id=rex::cvar::GetFlagByName("fnr3_resolution");
    for(const auto& p:fnr3::port::Resolutions()) if(p.id==id)return p;
    throw std::runtime_error("Unsupported native guest canvas");
  }();
  return selected;
}
// The value the GPU plugin uses, so both sides always agree on the layout.
const fnr3::port::canvas::NativeCanvas& SingleBand() {
  static const fnr3::port::canvas::NativeCanvas canvas{
      uint32_t(std::stoul(rex::cvar::GetFlagByName("fnr3_canvas_width"))),
      uint32_t(std::stoul(rex::cvar::GetFlagByName("fnr3_canvas_height")))};
  return canvas;
}
// Planes in the window use no guest memory. Only the console layout needs
// larger guest budgets.
unsigned ExtraGuestMemoryMiB() {
  return SingleBand().Enabled() ? 0u : ActiveCanvas().ExtraPlaneMiB();
}
}
extern "C" void __imp__sub_82269790(PPCContext&,uint8_t*);
extern "C" void sub_82269790(PPCContext& ctx,uint8_t* base) {
  __imp__sub_82269790(ctx,base);
  const auto& p=ActiveCanvas();
  REX_STORE_U32(0x82842B54,std::bit_cast<uint32_t>(float(p.width)));
  REX_STORE_U32(0x82842B58,std::bit_cast<uint32_t>(float(p.height)));
  REXLOG_INFO("FNR3: guest canvas {}x{}, scale {}, internal {}x{}",p.width,p.height,1,p.width,p.height);
}
extern "C" void __imp__sub_8226DAE0(PPCContext&,uint8_t*);
extern "C" void sub_8226DAE0(PPCContext& ctx,uint8_t* base) {
  if(ExtraGuestMemoryMiB()) {
    const uint32_t old=REX_LOAD_U32(0x827FCE80);
    if(old!=400u*1024*1024) rex::FatalError("Unexpected root budget in native canvas initialization");
    // The 512 MiB physical parent also serves allocations outside this root.
    // At 448 MiB the Pause menu's separate physical allocation fails; 400 MiB
    // cannot hold the enlarged category at 1080p. Keep 80 MiB outside the root
    // while preserving the category's full canvas budget below.
    const auto root_extra=std::min(32u,ExtraGuestMemoryMiB());
    REX_STORE_U32(0x827FCE80,(400u+root_extra)*1024*1024);
    REXLOG_WARN("FNR3 root physical budget {} -> {} bytes",old,REX_LOAD_U32(0x827FCE80));
  }
  __imp__sub_8226DAE0(ctx,base);
}
extern "C" void __imp__sub_8226DEB0(PPCContext&,uint8_t*);
extern "C" void sub_8226DEB0(PPCContext& ctx,uint8_t* base) {
  if(ExtraGuestMemoryMiB() && ctx.lr==0x8226D5C4) {
    const uint32_t old=REX_LOAD_U32(ctx.r3.u32+4);
    if(old!=244u*1024*1024) rex::FatalError("Unexpected category1 budget in native canvas initialization");
    REX_STORE_U32(ctx.r3.u32+4,(244u+ExtraGuestMemoryMiB())*1024*1024);
    REXLOG_WARN("FNR3 category1 physical budget {} -> {} bytes",old,REX_LOAD_U32(ctx.r3.u32+4));
  }
  __imp__sub_8226DEB0(ctx,base);
}
extern "C" void __imp__sub_8251B4F8(PPCContext&,uint8_t*);
extern "C" void sub_8251B4F8(PPCContext& ctx,uint8_t* base) {
  const bool observe=ExtraGuestMemoryMiB() && ctx.lr==0x8226DB64;
  const uint32_t size=ctx.r3.u32;
  __imp__sub_8251B4F8(ctx,base);
  if(observe) {
    REXLOG_WARN("FNR3 normal physical reservation bytes={} returned={:08X}",size,ctx.r3.u32);
    if(!ctx.r3.u32) rex::FatalError("Native canvas physical reservation failed; cannot use a different allocator owner");
  }
}


extern "C" void __imp__sub_82233578(PPCContext&,uint8_t*);
extern "C" void sub_82233578(PPCContext& ctx,uint8_t* base) {
  const uint32_t owner=ctx.r3.u32;
  __imp__sub_82233578(ctx,base);
  if(ActiveCanvas().width==1280 || !ctx.r3.u32) return;
  const uint32_t player=REX_LOAD_U32(owner+24),desc=REX_LOAD_U32(owner+80);
  if(!player||!desc)return;
  const uint32_t renderer=REX_LOAD_U32(player+148);
  if(!renderer)return;
  const uint32_t quad=REX_LOAD_U32(renderer+4),state=REX_LOAD_U32(renderer+76);
  const uint32_t mw=REX_LOAD_U32(player+96),mh=REX_LOAD_U32(player+100);
  const uint32_t tw=REX_LOAD_U32(desc+128),th=REX_LOAD_U32(desc+132);
  if(REX_LOAD_U32(player+176)>=5 || (state!=1&&state!=2)||!quad||!mw||!mh||!tw||!th) {
    REXLOG_WARN("FNR3 movie fit skipped player_state={} renderer_state={} quad={:08X} movie={}x{} target={}x{}",
      REX_LOAD_U32(player+176),state,quad,mw,mh,tw,th);return;
  }
  const float scale=std::min(float(tw)/float(mw),float(th)/float(mh));
  const float x=std::max(0.f,(float(tw)-float(mw)*scale)*.5f);
  const float y=std::max(0.f,(float(th)-float(mh)*scale)*.5f);
  const std::array<float,4> values{x,y,scale,scale};
  const std::array<uint32_t,4> p_offsets{76,80,88,92},r_offsets{52,56,64,68},methods{20,24,44,48};
  const PPCContext returned=ctx;
  for(size_t i=0;i<values.size();++i) {
    REX_STORE_U32(player+p_offsets[i],std::bit_cast<uint32_t>(values[i]));
    REX_STORE_U32(renderer+r_offsets[i],std::bit_cast<uint32_t>(values[i]));
    const uint32_t table=REX_LOAD_U32(quad);
    ctx=returned;ctx.r3.u64=quad;ctx.f1.f64=double(values[i]);ctx.ctr.u64=REX_LOAD_U32(table+methods[i]);
    REX_CALL_INDIRECT_FUNC(ctx.ctr.u32);
  }
  ctx=returned;
  REXLOG_WARN("FNR3 movie fit active movie={}x{} target={}x{} position={},{} scale={} quad={:08X} actual={},{},{},{}",
    mw,mh,tw,th,x,y,scale,quad,std::bit_cast<float>(REX_LOAD_U32(quad+60)),std::bit_cast<float>(REX_LOAD_U32(quad+64)),
    std::bit_cast<float>(REX_LOAD_U32(quad+72)),std::bit_cast<float>(REX_LOAD_U32(quad+76)));
}


namespace { thread_local uint32_t ui_primitive_depth=0; }
extern "C" void __imp__sub_821D51C8(PPCContext&,uint8_t*);
extern "C" void sub_821D51C8(PPCContext& ctx,uint8_t* base) {
  if(ActiveCanvas().width==1280){__imp__sub_821D51C8(ctx,base);return;}
  // This node owns its embedded UI primitive and draws it synchronously.
  struct Scope {Scope(){++ui_primitive_depth;} ~Scope(){--ui_primitive_depth;}} scope;
  __imp__sub_821D51C8(ctx,base);
}

// The loading screen draws its authored background and animated icon outside
// the UI tree. The subsequent 0x82315730 draw reuses the rendered background
// at native dimensions. Scaling that draw again would crop the artwork.
std::array<float, 2> Fnr3EnginePrimitiveScale(uint8_t* base, uint32_t caller) {
  const bool loading_art = caller == 0x82316334u || caller == 0x82315744u;
  if(!ui_primitive_depth && !loading_art) return {1.f,1.f};
  const uint32_t desc=REX_LOAD_U32(0x8280F24C);
  if(!desc || REX_LOAD_U32(desc+108)!=2) return {1.f,1.f};
  return {float(ActiveCanvas().width)/1280.f,
          float(ActiveCanvas().height)/720.f};
}

namespace { thread_local uint32_t engine_text_depth=0; }
extern "C" void __imp__sub_82237568(PPCContext&,uint8_t*);
extern "C" void sub_82237568(PPCContext& ctx,uint8_t* base) {
  if(ActiveCanvas().width==1280){__imp__sub_82237568(ctx,base);return;}
  struct Scope {Scope(){++engine_text_depth;} ~Scope(){--engine_text_depth;}} scope;
  __imp__sub_82237568(ctx,base);
}


void Fnr3ScaleEngineFontMatrix(PPCContext& ctx,uint8_t* base) {
  if(engine_text_depth && REX_LOAD_U8(ctx.r11.u32+92)!=3) {
    const uint32_t desc=REX_LOAD_U32(0x8280F24C);
    if(desc && REX_LOAD_U32(desc+108)==2) {
      const float sx=float(ActiveCanvas().width)/1280.f;
      const float sy=float(ActiveCanvas().height)/720.f;
      for(uint32_t row=0;row<4;++row) {
        const uint32_t x=ctx.r1.u32+80+row*16,y=x+4;
        REX_STORE_U32(x,std::bit_cast<uint32_t>(std::bit_cast<float>(REX_LOAD_U32(x))*sx));
        REX_STORE_U32(y,std::bit_cast<uint32_t>(std::bit_cast<float>(REX_LOAD_U32(y))*sy));
      }
    }
  }
}

void Fnr3DrawBloom(PPCContext& ctx,uint8_t* base,uint32_t texture) {
 const auto device=ctx.r3.u32;
 const auto type=REX_LOAD_U32(texture+36)&0x600u;
 const auto packed=REX_LOAD_U32(texture+24);
 const auto width=(packed&(type==0x400u?0x7ffu:0x1fffu))+1;
 const auto height=((packed>>(type==0x400u?11:13))&(type==0x400u?0x7ffu:0x1fffu))+1;
 if (type==0x400u || width>512 || height>512 || !width || !height) {
  sub_82379358(ctx,base); return;
 }
 const auto tl=REX_LOAD_U32(device+11524),br=REX_LOAD_U32(device+11528);
 const auto entry=ctx;
 ctx.r3.u64=device;ctx.r4.u64=0;ctx.r5.u64=0;ctx.r6.u64=width;ctx.r7.u64=height;
 sub_823703F8(ctx,base);
 ctx=entry;
 sub_82379358(ctx,base);
 const auto returned=ctx;
 ctx.r3.u64=device;ctx.r4.s64=int32_t(tl<<17)>>17;ctx.r5.s64=int32_t(tl<<1)>>17;
 ctx.r6.s64=int32_t(br<<17)>>17;ctx.r7.s64=int32_t(br<<1)>>17;
 sub_823703F8(ctx,base);
 ctx=returned;
}

// Single EDRAM band. The console renders the canvas in several bands and the
// command processor repeats every draw in each of them. With the enlarged host
// EDRAM the whole canvas is one band, with the same surfaces, formats and MSAA.
uint32_t Fnr3LayoutTileLimit() {
  return SingleBand().Enabled() ? UINT32_MAX : fnr3::port::canvas::kRetailEdramTiles;
}
uint32_t Fnr3SurfaceTileLimit() { return SingleBand().GuestTileLimit(); }
uint32_t Fnr3EdramBaseMask() { return SingleBand().Enabled() ? 0xFFFFu : 0xFFFu; }

uint32_t Fnr3NativeBand(uint8_t* base,uint32_t layout,uint32_t width,uint32_t height) {
  const auto& canvas=SingleBand();
  if(!canvas.Enabled())return height;
  if(width>canvas.width || height>canvas.height)
    rex::FatalError("Guest layout exceeds the native canvas");
  const uint32_t surface=fnr3::port::canvas::Align(height,32);
  // One band keeps the retail path with two front buffers. No band at all
  // selects another one, with a single front buffer, never used on the console.
  REX_STORE_U32(layout+128,1);
  REX_STORE_U32(layout+132,0);
  REX_STORE_U32(layout+136,0);
  REX_STORE_U32(layout+140,width);
  REX_STORE_U32(layout+144,height);
  REXLOG_INFO("FNR3: single band {}x{}, surfaces {}x{} of {} EDRAM tiles, {} addressable",
    width,height,width,surface,canvas.SurfaceTiles(),canvas.GuestTileLimit());
  return surface;
}

// The eight full canvas planes are only written by resolves and only read as
// textures. Their guest allocation keeps one page, as an identity that the GPU
// plugin maps to a window above the 512 MiB of guest memory.
namespace {
fnr3::port::canvas::PlaneBridge plane_bridge;
thread_local bool plane_pending=false;
bool IsPlaneCaller(uint64_t lr) {
  return lr==0x822495D4 || lr==0x82249668 ||  // Color and depth copies.
         lr==0x826DD574 || lr==0x826DD5B4;    // Front buffers.
}
}
extern "C" FNR3_PLANE_BRIDGE_EXPORT fnr3::port::canvas::PlaneBridge* Fnr3GetPlaneBridge() {
  return &plane_bridge;
}
uint32_t Fnr3PlaneAllocation(uint32_t bytes) {
  if(!plane_pending)return bytes;
  if(bytes>SingleBand().PlaneBytes())rex::FatalError("Native canvas plane exceeds its window");
  return fnr3::port::canvas::kPlaneHandleBytes;
}
uint32_t Fnr3ResolveDestination(uint8_t* base,uint32_t texture,uint32_t address) {
  if(!plane_bridge.active.load(std::memory_order_relaxed))return address;
  const uint32_t page=fnr3::port::canvas::PhysicalPage(REX_LOAD_U32(texture+20)&~0xFFFu);
  return address+((fnr3::port::canvas::TranslatePlanePage(&plane_bridge,page)-page)<<12);
}

extern "C" void __imp__sub_8223FC40(PPCContext&,uint8_t*);
namespace {
fnr3::port::canvas::SurfaceCursor surface_cursor;
constexpr uint32_t kSurfacePointer=0x82842A94;
void CreateSurface(PPCContext& ctx,uint8_t* base,bool depth) {
  const auto& canvas=SingleBand();
  const uint32_t width=uint16_t(ctx.r4.u32),samples=ctx.r7.u32>>24&0xF,format=ctx.r8.u32&63;
  const uint32_t msaa=samples==2?1:samples==4?2:0;
  uint32_t height=uint16_t(ctx.r5.u32);
  // The band clear and the resolves cover whole 32-row blocks. Only the scene,
  // the one with antialiasing, is padded: the title centers the video in the
  // height of its own surface, and extra rows would push the picture down.
  if(msaa==1 && width==canvas.width && height==canvas.height)
    ctx.r5.u64=height=canvas.SurfaceHeight();
  const bool scene=msaa==1 && width==canvas.width && height==canvas.SurfaceHeight();
  const uint32_t tiles=fnr3::port::canvas::GuestSurfaceTiles(
    width,height,msaa,format==21||format==32||format==37);
  const auto placement=fnr3::port::canvas::PlaceSurface(
    canvas,surface_cursor,REX_LOAD_U32(kSurfacePointer),tiles,scene,depth);
  if(placement.base+tiles>canvas.GuestTileLimit())
    REXLOG_ERROR("FNR3: EDRAM surface {}x{} msaa {} of {} tiles exceeds its region",width,height,msaa,tiles);
  REX_STORE_U32(kSurfacePointer,placement.base);
  __imp__sub_8223FC40(ctx,base);
  REX_STORE_U32(kSurfacePointer,placement.pointer);
}
}
extern "C" void sub_8223FC40(PPCContext& ctx,uint8_t* base) {
  const auto& canvas=SingleBand();
  const uint32_t kind=ctx.r7.u32&0xFF;
  if(canvas.Enabled() && (kind==1 || kind==2) && !(ctx.r7.u32&0x100)) {
    CreateSurface(ctx,base,kind==2);return;
  }
  if(!canvas.Enabled() || uint16_t(ctx.r4.u32)!=canvas.width ||
     uint16_t(ctx.r5.u32)!=canvas.height) {
    __imp__sub_8223FC40(ctx,base);return;
  }
  if(kind!=8 || !IsPlaneCaller(ctx.lr)) {__imp__sub_8223FC40(ctx,base);return;}
  // Keep the original allocation if every slot is taken.
  bool available=false;
  for(const auto& slot:plane_bridge.slots)available|=!slot.load(std::memory_order_relaxed);
  if(!available)REXLOG_ERROR("FNR3: no free slot for a native canvas plane");
  plane_pending=available;
  __imp__sub_8223FC40(ctx,base);
  plane_pending=false;
  if(!available)return;
  const uint32_t address=ctx.r3.u32?REX_LOAD_U32(ctx.r3.u32+20)&~0xFFFu:0;
  if(!address)rex::FatalError("Native canvas plane handle was not allocated");
  const uint32_t window=fnr3::port::canvas::RegisterPlane(
    plane_bridge,canvas,fnr3::port::canvas::PhysicalPage(address));
  REXLOG_INFO("FNR3: native canvas plane {:08X} -> GPU window {:08X}, {} bytes",
    address,window<<12,canvas.PlaneBytes());
}
extern "C" void __imp__sub_8223FED8(PPCContext&,uint8_t*);
extern "C" void sub_8223FED8(PPCContext& ctx,uint8_t* base) {
  const uint32_t resource=ctx.r3.u32;
  const uint32_t kind=plane_bridge.active.load(std::memory_order_relaxed)?REX_LOAD_U8(resource+64):0;
  if(kind==4 || kind==8)
    fnr3::port::canvas::ReleasePlane(plane_bridge,
      fnr3::port::canvas::PhysicalPage(REX_LOAD_U32(resource+20)&~0xFFFu));
  __imp__sub_8223FED8(ctx,base);
}
