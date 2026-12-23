// Native canvas and presentation hooks. Project work: djultra64.
#pragma once
#include <rex/ppc/context.h>
#include <cstdint>
#include <array>
std::array<float, 2> Fnr3EnginePrimitiveScale(uint8_t* base, uint32_t caller = 0);
void Fnr3ScaleEngineFontMatrix(PPCContext& ctx, uint8_t* base);
void Fnr3DrawBloom(PPCContext& ctx, uint8_t* base, uint32_t texture);

// Single EDRAM band, called from the transformed layout, allocator and resolve
// code. All of them return the original value with the console layout.
uint32_t Fnr3LayoutTileLimit();
uint32_t Fnr3SurfaceTileLimit();
uint32_t Fnr3EdramBaseMask();
// Stores the band table of a canvas that fits; returns the surface height.
uint32_t Fnr3NativeBand(uint8_t* base, uint32_t layout, uint32_t width, uint32_t height);
uint32_t Fnr3PlaneAllocation(uint32_t bytes);
uint32_t Fnr3ResolveDestination(uint8_t* base, uint32_t texture, uint32_t address);
