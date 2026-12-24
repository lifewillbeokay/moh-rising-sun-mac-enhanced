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
    set(needle "m_module->dispatch(&m_guest, linked_dispatch_address);")
    string(REPLACE "${needle}" [=[if (!((linked_dispatch_address == 0x800b0a70 ||
                linked_dispatch_address == 0x8012c4dc ||
                linked_dispatch_address == 0x80174930 ||
                linked_dispatch_address == 0x80175944) &&
               !lockstep_enabled && !m_guest.host_call && !m_has_rel_modules &&
               enhanced::play::intercept(m_guest)))
            m_module->dispatch(&m_guest, linked_dispatch_address);]=] hooked "${routed}")
    if(hooked STREQUAL routed)
        message(FATAL_ERROR "GR8E69 dispatch boundary missing")
    endif()
    set(overlay "${CMAKE_BINARY_DIR}/classic_run.cpp")
    file(CONFIGURE OUTPUT "${overlay}" CONTENT "#include \"Worker.hpp\"\n#include \"Dispatch.hpp\"\n#include \"Play.hpp\"\n@hooked@" @ONLY)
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

# Keep the card and state format unchanged. Only Enhanced opts into atomic
# publication and per-file backups, after the pinned writer finishes.
function(enhanced_source target relative digest header)
    set(src "${CMAKE_SOURCE_DIR}/vendor/dolphin/Source/Core/${relative}")
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${src}")
    file(SHA256 "${src}" sha)
    if(NOT sha STREQUAL digest)
        message(FATAL_ERROR "Review Enhanced integration in ${relative}")
    endif()
    file(READ "${src}" original)
    set(content "${original}")
    set(i 4)
    while(i LESS ARGC)
        math(EXPR j "${i} + 1")
        string(REPLACE "${ARGV${i}}" "${ARGV${j}}" updated "${content}")
        if(updated STREQUAL content)
            message(FATAL_ERROR "Missing integration point in ${relative}")
        endif()
        set(content "${updated}")
        math(EXPR i "${i} + 2")
    endwhile()
    get_filename_component(name "${src}" NAME)
    set(output "${CMAKE_BINARY_DIR}/enhanced_${name}")
    file(CONFIGURE OUTPUT "${output}" CONTENT "#include \"${header}\"\n@content@" @ONLY)
    set_source_files_properties("${src}" TARGET_DIRECTORY ${target} PROPERTIES HEADER_FILE_ONLY TRUE)
    set_source_files_properties("${output}" TARGET_DIRECTORY ${target} PROPERTIES
        INCLUDE_DIRECTORIES "${CMAKE_CURRENT_FUNCTION_LIST_DIR}/../runtime")
    target_sources(${target} PRIVATE "${output}")
endfunction()

function(enhanced_saves)
    enhanced_source(core Core/HW/GCMemcard/GCMemcardDirectory.cpp
        c5d7d1c547efa9a5be0b39ffab8a1dda5852c8647fe20648c4a791b9438d7916 Saves.hpp
        [=[File::IOFile gci(save.m_filename, "wb");]=]
        [=[if (enhanced::saves::enabled && !std::memcmp(&save.m_gci_header, "GR8E69", 6))
        {
          save.m_dirty = !enhanced::saves::writeCard(save.m_filename, [&](FILE* out) {
            if (!std::fwrite(&save.m_gci_header, Memcard::DENTRY_SIZE, 1, out))
              return false;
            for (const auto& block : save.m_save_data)
              if (!std::fwrite(block.m_block.data(), Memcard::BLOCK_SIZE, 1, out))
                return false;
            return true;
          });
          Core::DisplayMessage(save.m_dirty ? "Card write failed. Previous save retained." :
                                              "Memory card saved", save.m_dirty ? 10000 : 2000);
          continue;
        }
        File::IOFile gci(save.m_filename, "wb");]=]
        # A state stores absolute paths. Keep the active card directory
        # when restoring, including in disposable test sessions.
        "p.Do(m_save_directory);"
        [=[if (enhanced::saves::enabled && p.IsReadMode())
  {
    std::string saved_directory;
    p.Do(saved_directory);
  }
  else
    p.Do(m_save_directory);]=]
        "p.DoEachElement(m_saves, [](PointerWrap& p_, Memcard::GCIFile& save) { save.DoState(p_); });"
        [=[p.DoEachElement(m_saves, [this](PointerWrap& p_, Memcard::GCIFile& save) {
    save.DoState(p_);
    if (enhanced::saves::enabled && p_.IsReadMode())
      save.m_filename = enhanced::saves::localCardPath(m_save_directory, save.m_filename);
  });]=])
    enhanced_source(core Core/State.cpp
        4e3c656c2153fdde6c323b638262bf4cf2937ce621845ba8a37fa647ce1e4c6b Saves.hpp
        "if (!f.IsGood())\n    Core::DisplayMessage(\"Failed to write state file\", 2000);"
        [=[if (enhanced::saves::enabled)
  {
    const bool good = f.IsGood() && f.Flush();
    if (!f.Close() || !good || !enhanced::saves::publish(temp_filename, filename, false))
    {
      File::Delete(temp_filename);
      Core::DisplayMessage("State write failed. Previous save retained.", 6000);
    }
    else
      Core::DisplayMessage("Saved " + std::filesystem::path(filename).filename().string(), 2000);
    return;
  }
  if (!f.IsGood())
    Core::DisplayMessage("Failed to write state file", 2000);]=])
endfunction()
cmake_language(DEFER CALL enhanced_saves)

function(enhanced_hud)
    # The text and sprite passes use negative depth scales. Preserve the
    # full-screen depth clears that precede world and weapon rendering.
    enhanced_source(videocommon VideoCommon/VertexShaderManager.cpp
        d06def60d70c8adbc48b097ab1fdb4a970349898cc6a83e90470b5aa613577aa Play.hpp
        "g_stats.g2proj = m_projection_matrix;"
        [=[const auto horizontal = enhanced::play::orthoFactor(rawProjection[4]);
    m_projection_matrix[0] *= horizontal;
    m_projection_matrix[3] *= horizontal;
    g_stats.g2proj = m_projection_matrix;]=])
endfunction()
cmake_language(DEFER CALL enhanced_hud)


# The standalone runtime suggests a Misc menu that the port does not expose.
function(enhanced_pause_title)
    enhanced_source(moderngekko DolphinNoGUI/PlatformMacos.mm
        ad5d4a156f737cdca1d3fca3935ead6b991469e1df30de3319a0b4f97b271fa9 Play.hpp
        [=[@"Paused — Misc > Toggle pause to resume"]=]
        [=[(enhanced::play::session ? @"Paused" : @"Paused — Misc > Toggle pause to resume")]=])
    set_source_files_properties("${CMAKE_BINARY_DIR}/enhanced_PlatformMacos.mm"
        TARGET_DIRECTORY moderngekko PROPERTIES COMPILE_OPTIONS "-fobjc-arc")
endfunction()
cmake_language(DEFER CALL enhanced_pause_title)
