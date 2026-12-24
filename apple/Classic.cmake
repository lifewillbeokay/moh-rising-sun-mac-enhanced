# Loaded by CMAKE_PROJECT_ModernGekko_INCLUDE. Add our Mac frontend to the
# pinned runtime's build without changing the dependency's working tree.
function(add_rising_sun)
    get_filename_component(port "${CMAKE_CURRENT_FUNCTION_LIST_DIR}/.." ABSOLUTE)
    add_executable(RisingSun "${port}/apple/Main.mm" "${port}/apple/Enhanced.mm" "${port}/runtime/Classic.cpp")
    target_compile_features(RisingSun PRIVATE cxx_std_23)
    target_compile_definitions(RisingSun PRIVATE _ARCH_64=1 _M_ARM_64=1)
    target_include_directories(RisingSun PRIVATE "${port}/runtime"
        "${CMAKE_SOURCE_DIR}/vendor/dolphin/Source/Core"
        "${CMAKE_SOURCE_DIR}/vendor/dolphin/GXRuntime/include")
    target_link_libraries(RisingSun PRIVATE ModernGekko::Runtime core uicommon
        "-framework Foundation" "-framework AppKit" "-framework GameController" "-framework CoreGraphics")
    set_source_files_properties("${port}/apple/Main.mm" "${port}/apple/Enhanced.mm" PROPERTIES COMPILE_OPTIONS "-fobjc-arc")
    set_target_properties(RisingSun PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/classic")
endfunction()
cmake_language(DEFER CALL add_rising_sun)

# Extend the existing idle check in a build-local copy. Fail closed if the
# pinned runtime changes. The upstream checkout and the game stay unmodified.
function(classic_idle)
    set(src "${CMAKE_SOURCE_DIR}/vendor/dolphin/Source/Core/Core/PowerPC/StaticRecomp/StaticRecompCore_Run.cpp")
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${src}")
    file(SHA256 "${src}" digest)
    if(NOT digest STREQUAL "bbfb1f7976a50fdd44c04f3f3e6997812c07e877eef3ca0ce092f5a78ecd04b6")
        message(FATAL_ERROR "Unexpected RecompCore CPU loop. Review the GR8E69 idle check.")
    endif()
    file(READ "${src}" original)
    set(needle "if (m_guest.pc == m_idle_pc && m_idle_pc != 0)")
    string(REPLACE "${needle}" [=[if ((m_guest.pc == m_idle_pc && m_idle_pc != 0) ||
              (m_guest.pc == classic::worker::ResumePC && !lockstep_enabled &&
               fast_dispatchable_at(m_guest.pc) && classic::worker::canIdle(m_guest, ppc)))]=]
        patched "${original}")
    if(patched STREQUAL original)
        message(FATAL_ERROR "RecompCore idle check not found")
    endif()
    # Initialise the existing ARM64 fallback only for the profiled Enhanced
    # ranges. Keep the runtime's ordinary path for debugging and host calls.
    set(needle "const bool lockstep_enabled = m_lockstep_verifier->IsEnabled();")
    string(REPLACE "${needle}" [=[const bool lockstep_enabled = m_lockstep_verifier->IsEnabled();
  if (enhanced::dispatch::enabled && m_fallback_jit && m_module &&
      !lockstep_enabled && !dispatch_trace && !m_guest.host_call &&
      !m_direct_boundary_enabled && m_forced_fallback_ranges.empty() &&
      enhanced::dispatch::route(*m_module, m_chunk_lookup_table))
    std::fprintf(stderr, "[enhanced] ARM64 rendering ranges active\n");]=]
        routed "${patched}")
    if(routed STREQUAL patched)
        message(FATAL_ERROR "RecompCore dispatch setup not found")
    endif()
    set(overlay "${CMAKE_BINARY_DIR}/classic_run.cpp")
    file(CONFIGURE OUTPUT "${overlay}" CONTENT "#include \"Worker.hpp\"\n#include \"Dispatch.hpp\"\n@routed@" @ONLY)
    set_source_files_properties("${src}" TARGET_DIRECTORY core PROPERTIES HEADER_FILE_ONLY TRUE)
    set_source_files_properties("${overlay}" TARGET_DIRECTORY core PROPERTIES
        INCLUDE_DIRECTORIES "${CMAKE_CURRENT_FUNCTION_LIST_DIR}/../runtime")
    target_sources(core PRIVATE "${overlay}")
endfunction()
cmake_language(DEFER CALL classic_idle)

# A failed speculative assumption asks JitInterface to invalidate and retry.
# With StaticRecompCore as the primary backend, that request updates the
# primary cache, leaving the failing fallback block in a retry loop. Compile
# the general paths in the Enhanced fallback instead (including nonzero GQR).
function(enhanced_arm64)
    set(src "${CMAKE_SOURCE_DIR}/vendor/dolphin/Source/Core/Core/PowerPC/JitArm64/JitArm64_Compile.cpp")
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${src}")
    file(SHA256 "${src}" digest)
    if(NOT digest STREQUAL "4486c84746ab2955f6f2689aa0235e82e87863c81549fbafb9b47b394bc143eb")
        message(FATAL_ERROR "Unexpected RecompCore ARM64 compiler. Review fallback assumptions.")
    endif()
    file(READ "${src}" patched)
    foreach(check IN ITEMS "code_block.m_gqr_used.Count() == 1" "!js.noSpeculativeConstantsAddresses.contains(js.blockStart)")
        string(REPLACE "if (${check}" "if (!(enhanced::dispatch::enabled && IsStaticRecompFallback()) && ${check}"
               replacement "${patched}")
        if(replacement STREQUAL patched)
            message(FATAL_ERROR "ARM64 speculation guard not found")
        endif()
        set(patched "${replacement}")
    endforeach()
    set(overlay "${CMAKE_BINARY_DIR}/enhanced_arm64.cpp")
    file(CONFIGURE OUTPUT "${overlay}" CONTENT "#include \"Dispatch.hpp\"\n@patched@" @ONLY)
    set_source_files_properties("${src}" TARGET_DIRECTORY core PROPERTIES HEADER_FILE_ONLY TRUE)
    set_source_files_properties("${overlay}" TARGET_DIRECTORY core PROPERTIES
        INCLUDE_DIRECTORIES "${CMAKE_CURRENT_FUNCTION_LIST_DIR}/../runtime")
    target_sources(core PRIVATE "${overlay}")
endfunction()
cmake_language(DEFER CALL enhanced_arm64)
