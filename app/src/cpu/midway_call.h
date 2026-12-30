// midway-nx (2026-12-29): a game function found by its address, from hand-written code. rex::runtime::ResolveIndirectFunction takes a lock and
// searches a map each time: fine for a call now and then, not for one an object, a unit or a particle. Here the last answers are kept, for all
// threads: a word holds the address and how far its function lies from this table, so it is read and written at once.
#pragma once
#include <rex/hook.h>
#include <rex/ppc.h>

#include <atomic>
#include <cstdint>

namespace midway {
inline std::atomic<uint64_t> g_found[512];

inline PPCFunc* Function(uint32_t address) {
  std::atomic<uint64_t>& place = g_found[(address >> 2 ^ address >> 11) & 511];
  const intptr_t here = reinterpret_cast<intptr_t>(&g_found);
  const uint64_t kept = place.load(std::memory_order_relaxed);
  if (uint32_t(kept) == address) [[likely]] return reinterpret_cast<PPCFunc*>(here + int32_t(kept >> 32));
  PPCFunc* const function = rex::runtime::ResolveIndirectFunction(address);
  const intptr_t away = reinterpret_cast<intptr_t>(function) - here;
  if (address && away == int32_t(away)) place.store(uint64_t(uint32_t(int32_t(away))) << 32 | address, std::memory_order_relaxed);
  return function;
}
inline void Call(uint32_t address, PPCContext& ctx, uint8_t* base) { rex::ppc::CallGuest(Function(address), ctx, base); }
}  // namespace midway
