# Included inside classic_idle() after the pinned CPU loop is routed.
# The compact lookup only replaces the verified-only dispatch predicate.
# Calls that may need to hash guest RAM still go through DispatchableAt.
string(REPLACE "const auto fast_dispatchable_at = [this](u32 address) {"
    [=[const bool compact = enhanced::dispatch::active &&
      enhanced::dispatch::compactLayout(m_chunk_lookup_table, m_lookup_ram_size, m_chunk_state.size());
  const auto fast_dispatchable_at = [this, compact](u32 address) {]=]
    compact_loop "${hooked}")
string(REPLACE "    int lookup_index = -1;"
    [=[    if (compact && enhanced::dispatch::inMain(address))
      return enhanced::dispatch::verifiedMain(address, m_chunk_state, CHUNK_VERIFIED);
    int lookup_index = -1;]=]
    updated_loop "${compact_loop}")
if(compact_loop STREQUAL hooked OR updated_loop STREQUAL compact_loop)
    message(FATAL_ERROR "Review the Enhanced verified chunk lookup")
endif()
set(hooked "${updated_loop}")

enhanced_source(core Core/PowerPC/StaticRecomp/StaticRecompCore_Sync.cpp
    6c42c00d22a8474f830e539e535a24bcc44c59220144d59638c77887eea80c26 DispatchMemory.hpp
    [=[  for (int i = 0; i < 32; ++i)
  {
    std::memcpy(&ppc.ps[i].ps0, &s.fpr[i], sizeof(u64));
    std::memcpy(&ppc.ps[i].ps1, &s.ps1[i], sizeof(u64));
  }]=]
    [=[  enhanced::dispatch::syncPairs<true>(s, ppc.ps);]=]
    [=[  for (int i = 0; i < 32; ++i)
  {
    std::memcpy(&m_guest.fpr[i], &ppc.ps[i].ps0, sizeof(u64));
    std::memcpy(&m_guest.ps1[i], &ppc.ps[i].ps1, sizeof(u64));
  }]=]
    [=[  enhanced::dispatch::syncPairs<false>(m_guest, ppc.ps);]=])
