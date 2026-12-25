# Read EAGL's skin input at the two verified returns from its matrix upload.
# Insert at block entry, before register caching. Guest execution is unchanged.
set(marker "  // Conditionally add profiling code.")
string(REPLACE "${marker}" [=[
  if ((em_address == 0x801d665c || em_address == 0x801d6fd0) &&
      enhanced::dispatch::active && IsStaticRecompFallback() && !IsDebuggingEnabled() &&
      enhanced::skin::enabled())
    ABI_CallFunction(&enhanced::skin::capture<Core::System>, &m_system);
  // Conditionally add profiling code.]=] observed "${patched}")
if(observed STREQUAL patched)
    message(FATAL_ERROR "Review the EAGL skin capture boundary")
endif()
set(patched "#include \"Skinning.hpp\"\n${observed}")
