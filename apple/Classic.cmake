# Loaded by CMAKE_PROJECT_ModernGekko_INCLUDE. Add our Mac frontend to the
# pinned runtime's build without changing the dependency's working tree.
function(add_rising_sun)
    get_filename_component(port "${CMAKE_CURRENT_FUNCTION_LIST_DIR}/.." ABSOLUTE)
    add_executable(RisingSun "${port}/apple/Main.mm" "${port}/apple/Enhanced.mm"
        "${port}/apple/Eagl.mm" "${port}/apple/EaglScene.mm" "${port}/runtime/Classic.cpp" "${port}/runtime/SpatialAudio.cpp")
    target_compile_features(RisingSun PRIVATE cxx_std_23)
    target_compile_definitions(RisingSun PRIVATE _ARCH_64=1 _M_ARM_64=1)
    target_include_directories(RisingSun PRIVATE "${port}/runtime"
        "${CMAKE_SOURCE_DIR}/vendor/dolphin/Source/Core"
        "${CMAKE_SOURCE_DIR}/vendor/dolphin/GXRuntime/include")
    target_link_libraries(RisingSun PRIVATE ModernGekko::Runtime core uicommon
        "-framework Foundation" "-framework Metal" "-framework AppKit" "-framework GameController"
        "-framework CoreHaptics" "-framework CoreGraphics" "-framework AudioToolbox" "-framework CoreMotion")
    set_source_files_properties("${port}/apple/Main.mm" "${port}/apple/Enhanced.mm"
        "${port}/apple/Eagl.mm" "${port}/apple/EaglScene.mm" PROPERTIES COMPILE_OPTIONS "-fobjc-arc")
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
      !m_module_source.host_call_contains && !m_module_source.host_call_range_contains &&
      !m_direct_boundary_enabled && m_forced_fallback_ranges.empty() &&
      enhanced::dispatch::route(*m_module, m_chunk_lookup_table))
  {
    enhanced::dispatch::active = true;
    std::fprintf(stderr, "[enhanced] ARM64 rendering ranges active\n");
  }]=]
        routed "${patched}")
    if(routed STREQUAL patched)
        message(FATAL_ERROR "RecompCore dispatch setup not found")
    endif()
    set(needle "m_module->dispatch(&m_guest, linked_dispatch_address);")
    string(REPLACE "${needle}" [=[if (enhanced::eagl::staticMaterial(linked_dispatch_address) &&
              enhanced::dispatch::active && !lockstep_enabled && !m_has_rel_modules &&
              !m_direct_boundary_enabled && !m_guest.host_call && !IsDebuggingEnabled() &&
              !ppc.m_enable_dcache && !ppc.Exceptions)
            enhanced::eagl::captureStatic(m_guest);
          if (enhanced::soldiers::boundary(linked_dispatch_address) &&
              !lockstep_enabled && !m_has_rel_modules && !m_direct_boundary_enabled &&
              !IsDebuggingEnabled() && !ppc.m_enable_dcache && !ppc.Exceptions && !m_guest.host_call)
            enhanced::soldiers::prepare(m_guest);
          if (enhanced::audio::gunfire::boundary(linked_dispatch_address) &&
              !lockstep_enabled && !m_has_rel_modules && !m_direct_boundary_enabled &&
              !IsDebuggingEnabled() && !ppc.m_enable_dcache && !ppc.Exceptions && !m_guest.host_call &&
              m_guest.ram && m_guest.ram_size >= 0x1800000 && !m_guest.exception)
            enhanced::audio::gunfire::observe({m_guest.ram}, linked_dispatch_address, m_guest.lr,
                m_guest.gpr[1], m_guest.gpr[3], m_guest.gpr[4], m_guest.gpr[29]);
          if (enhanced::prop_projectiles::boundary(linked_dispatch_address) &&
              !lockstep_enabled && !m_has_rel_modules && !m_direct_boundary_enabled &&
              !IsDebuggingEnabled() && !ppc.m_enable_dcache && !ppc.Exceptions && !m_guest.host_call)
          {
            static_assert(enhanced::props::MovementCheck == enhanced::prop_projectiles::Tested);
            enhanced::prop_projectiles::intercept(m_guest);
            enhanced::props::refineMovement(m_guest);
          }
          if (enhanced::movie::boundary(linked_dispatch_address) &&
              !lockstep_enabled && !m_has_rel_modules && !m_direct_boundary_enabled &&
              !IsDebuggingEnabled() && !ppc.m_enable_dcache && !ppc.Exceptions)
            enhanced::movie::correct(m_guest);
          if (!(!lockstep_enabled && !m_has_rel_modules &&
                !m_direct_boundary_enabled && enhanced::interrupts::handle(m_guest)) &&
              !(enhanced::native60::boundary(linked_dispatch_address) && !lockstep_enabled &&
                !m_has_rel_modules && !m_direct_boundary_enabled && !IsDebuggingEnabled() &&
                !ppc.m_enable_dcache && !ppc.Exceptions && !m_guest.host_call &&
                enhanced::native60::intercept(m_guest)) &&
              !(enhanced::native::candidate(linked_dispatch_address) && !lockstep_enabled &&
                !m_has_rel_modules && !m_direct_boundary_enabled && !IsDebuggingEnabled() &&
                !ppc.m_enable_dcache && !ppc.Exceptions && enhanced::native::handle(m_guest)) &&
              !(enhanced::scoring::boundary(linked_dispatch_address) &&
                !lockstep_enabled && !m_has_rel_modules && !m_direct_boundary_enabled &&
                !m_guest.host_call && enhanced::scoring::intercept(m_guest)) &&
              !(enhanced::progression::boundary(linked_dispatch_address) &&
                !lockstep_enabled && !m_has_rel_modules && !m_direct_boundary_enabled &&
                !IsDebuggingEnabled() && !ppc.m_enable_dcache && !ppc.Exceptions &&
                !m_guest.host_call && enhanced::progression::intercept(m_guest)) &&
              !(enhanced::behavior::boundary(linked_dispatch_address) &&
                !lockstep_enabled && !m_has_rel_modules && !m_direct_boundary_enabled &&
                !m_guest.host_call && enhanced::behavior::intercept(m_guest)) &&
              !(enhanced::probes::boundary(linked_dispatch_address) &&
                !lockstep_enabled && !m_has_rel_modules && !m_direct_boundary_enabled &&
                !IsDebuggingEnabled() && !ppc.m_enable_dcache && !ppc.Exceptions &&
                !m_guest.host_call && enhanced::probes::intercept(m_guest)) &&
              !(enhanced::cover::boundary(linked_dispatch_address) &&
                !lockstep_enabled && !m_has_rel_modules && !m_direct_boundary_enabled &&
                !IsDebuggingEnabled() && !ppc.m_enable_dcache && !ppc.Exceptions &&
                !m_guest.host_call && enhanced::cover::intercept(m_guest)) &&
              !(enhanced::companions::boundary(linked_dispatch_address) &&
                !lockstep_enabled && !m_has_rel_modules && !m_direct_boundary_enabled &&
                !IsDebuggingEnabled() && !ppc.m_enable_dcache && !ppc.Exceptions &&
                !m_guest.host_call && enhanced::companions::intercept(m_guest)) &&
              !(enhanced::navigation::boundary(linked_dispatch_address) &&
                !lockstep_enabled && !m_has_rel_modules && !m_direct_boundary_enabled &&
                !m_guest.host_call && enhanced::navigation::intercept(m_guest)) &&
              !((linked_dispatch_address == 0x800b0a70 ||
                linked_dispatch_address == 0x8012c4dc ||
                linked_dispatch_address == 0x80174930 ||
                linked_dispatch_address == 0x80175944) &&
               !lockstep_enabled && !m_guest.host_call && !m_has_rel_modules &&
               enhanced::play::intercept(m_guest)))
            m_module->dispatch(&m_guest, linked_dispatch_address);]=] hooked "${routed}")
    if(hooked STREQUAL routed)
        message(FATAL_ERROR "GR8E69 dispatch boundary missing")
    endif()
    include("${CMAKE_CURRENT_FUNCTION_LIST_DIR}/Dispatch.cmake")
    set(overlay "${CMAKE_BINARY_DIR}/classic_run.cpp")
    file(CONFIGURE OUTPUT "${overlay}" CONTENT "#include \"Worker.hpp\"\n#include \"Dispatch.hpp\"\n#include \"Interrupts.hpp\"\n#include \"Native60.hpp\"\n#include \"Native.hpp\"\n#include \"Navigation.hpp\"\n#include \"Behavior.hpp\"\n#include \"Progression.hpp\"\n#include \"Companions.hpp\"\n#include \"CollisionProbes.hpp\"\n#include \"PropProjectiles.hpp\"\n#include \"PropMovement.hpp\"\n#include \"CoverClearance.hpp\"\n#include \"Scoring.hpp\"\n#include \"SoldierCapacity.hpp\"\n#include \"Gunfire.hpp\"\n#include \"MovieClock.hpp\"\n#include \"Eagl.hpp\"\n@hooked@" @ONLY)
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
    # Leave global block linking off for StaticRecomp. At finalization only
    # the exits between verified Enhanced ranges may use the native linker.
    set(needle "blocks.FinalizeBlock(*b, jo.enableBlocklink, code_block, m_code_buffer);")
    string(REPLACE "${needle}" [=[const bool local_links =
          !jo.enableBlocklink && IsStaticRecompFallback() && !IsDebuggingEnabled() &&
          !IsProfilingEnabled() && !SConfig::GetInstance().bJITNoBlockLinking &&
          enhanced::dispatch::prepareLinks(*b);
      blocks.FinalizeBlock(*b, jo.enableBlocklink || local_links, code_block, m_code_buffer);]=]
        linked "${patched}")
    if(linked STREQUAL patched)
        message(FATAL_ERROR "ARM64 block finalization not found")
    endif()
    set(patched "${linked}")
    include("${CMAKE_CURRENT_FUNCTION_LIST_DIR}/Skinning.cmake")
    include("${CMAKE_CURRENT_FUNCTION_LIST_DIR}/Eagl.cmake")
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
    if(relative STREQUAL "VideoCommon/VertexManagerBase.cpp")
        enhanced_batch_hooks(content)
    endif()
    get_filename_component(name "${src}" NAME)
    set(output "${CMAKE_BINARY_DIR}/enhanced_${name}")
    file(CONFIGURE OUTPUT "${output}" CONTENT "#include \"${header}\"\n@content@" @ONLY)
    set_source_files_properties("${src}" TARGET_DIRECTORY ${target} PROPERTIES HEADER_FILE_ONLY TRUE)
    set_source_files_properties("${output}" TARGET_DIRECTORY ${target} PROPERTIES
        INCLUDE_DIRECTORIES "${CMAKE_CURRENT_FUNCTION_LIST_DIR}/../runtime")
    target_sources(${target} PRIVATE "${output}")
endfunction()

include("${CMAKE_CURRENT_LIST_DIR}/Batch.cmake")
include("${CMAKE_CURRENT_LIST_DIR}/Geometry.cmake")

function(enhanced_cache_lines)
    enhanced_source(core Core/PowerPC/StaticRecomp/StaticRecompCore_SMC.cpp
        77313e4f890f4e393c76227fbb00c032433d290bfbf1d8ba0c9728521437590b CodeRanges.hpp
        [=[  u32 linked_address = address;
  ResolveNativeAddress(address, &linked_address, nullptr);]=]
        [=[  // The fallback JIT has already processed this invalidation. The
  // static guard only needs to demote overlapping translated chunks.
  if (!IsDebuggingEnabled() && m_active_rel_sections.empty() &&
      enhanced::cache::dataLine(*m_module, address, length))
    return;
  u32 linked_address = address;
  ResolveNativeAddress(address, &linked_address, nullptr);]=])
endfunction()
cmake_language(DEFER CALL enhanced_cache_lines)

function(enhanced_gather)
    enhanced_source(core Core/PowerPC/MMU.cpp
        31f62c611efa0a76565e222b9dcd207db18af986aa083f1992dbe67c4c48c58e Gather.hpp
        [=[#include "Core/PowerPC/MMU.h"]=]
        [=[#include "Core/PowerPC/MMU.h"
#include "Eagl.hpp"]=]
        [=[void MMU::Reset()
{]=]
        [=[void MMU::Reset()
{
  if (auto* s = enhanced::play::session; s && s->profiling)
    std::fprintf(stderr, "[eagl-mmu] enabled=1\n");]=]
        [=[u32 EFB_Read(const u32 addr)
{]=]
        [=[u32 EFB_Read(const u32 addr)
{
  enhanced::eagl::framebufferAccess(addr, false);]=]
        [=[void EFB_Write(u32 data, u32 addr)
{]=]
        [=[void EFB_Write(u32 data, u32 addr)
{
  enhanced::eagl::framebufferAccess(addr, true);]=]
        [=[  Memcheck(address, var, true, sizeof(T));]=]
        [=[  static_assert(GPFifo::GATHER_PIPE_SIZE == 32);
  if (enhanced::gather::append(enhanced::dispatch::active, address, static_cast<T>(var),
                               m_ppc_state, StaticRecompLockstep::g_hw_write_sink ||
                                                StaticRecompLockstep::g_lc_write_journal,
                               [this](u32 a) { return IsOptimizableGatherPipeWrite(a); }))
    return;
  Memcheck(address, var, true, sizeof(T));]=])
endfunction()
cmake_language(DEFER CALL enhanced_gather)

function(enhanced_saves)
    # Track the actual inserted volume. Selecting a menu item only schedules
    # a swap and the previous disc can still be present for a field.
    enhanced_source(core Core/HW/DVD/DVDInterfaceDisc.cpp
        3db257b0d4f8258526219f7fa31d2151825faa1e52b8688f23123810a325ad1b Discs.hpp
        "#include \"Core/HW/DVD/DVDInterface.h\""
        [=[#include "Core/HW/DVD/DVDInterface.h"
#include "Core/HW/Memmap.h"
#include "DiscRequest.hpp"]=]
        # Rebuild the pair from the actual volume at boot, manual/automatic
        # insertion and state restore. This also handles a Disc 2 replay boot.
        "if (auto_disc_change_paths)"
        [=[const auto number = enhanced::saves::enabled && disc ? disc->GetDiscNumber() : std::nullopt;
  const unsigned mounted = number && *number < 2 ? *number + 1u : 0u;
  if (enhanced::saves::enabled && has_disc)
    auto_disc_change_paths = enhanced::saves::discs.startingWith(mounted);
  if (auto_disc_change_paths)]=]
        "m_system.GetDVDThread().SetDisc(std::move(disc));"
        [=[m_system.GetDVDThread().SetDisc(std::move(disc));
  if (enhanced::saves::enabled)
  {
    enhanced::saves::mountedDisc = mounted;
    if (mounted)
      std::fprintf(stderr, "[disc] mounted=%u paired=%d restore=%d\n", mounted,
                   int(m_auto_disc_change_paths.size() == 2), int(had_disc));
    // Only a state restore replaces an inserted volume in place. Keep
    // the restored drive registers, pending reads and cover interrupts.
    if (had_disc && has_disc)
      return;
  }]=]
        "system.GetDVDInterface().AutoChangeDisc(Core::CPUThreadGuard{system});"
        [=[auto& di = system.GetDVDInterface();
  if (enhanced::saves::enabled && !enhanced::disc::requested(
          {system.GetMemory().GetRAM()}, enhanced::saves::mountedDisc,
          di.m_drive_state == DriveState::MotorStopped, di.m_DICVR.CVRINTMASK,
          !di.m_disc_path_to_insert.empty()))
    return;
  di.AutoChangeDisc(Core::CPUThreadGuard{system});]=]
        "if (!m_disc_path_to_insert.empty())"
        [=[if (enhanced::saves::enabled)
  {
    if (!m_disc_path_to_insert.empty())
      return;
    if (!enhanced::saves::stageInsertion(new_path))
    {
      // The paired list always starts with the current volume.
      m_auto_disc_change_index = 0;
      Core::DisplayMessage("Disc unavailable. Reopen with Option to select both discs.", 5000);
      return;
    }
  }
  if (!m_disc_path_to_insert.empty())]=]
        "m_disc_path_to_insert = new_path;"
        [=[if (enhanced::saves::enabled)
    enhanced::saves::mountedDisc = 0;
  m_disc_path_to_insert = new_path;]=]
        "DiscIO::CreateDiscForCore(di.m_disc_path_to_insert);"
        [=[enhanced::saves::enabled ? std::move(enhanced::saves::pendingDisc) :
                                DiscIO::CreateDiscForCore(di.m_disc_path_to_insert);]=])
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
        4e3c656c2153fdde6c323b638262bf4cf2937ce621845ba8a37fa647ce1e4c6b Discs.hpp
        # Capture the disc on the CPU thread before handing off compression.
        "struct CompressAndDumpStateArgs\n{"
        [=[struct CompressAndDumpStateArgs
{
  unsigned disc = 0;]=]
        "CompressAndDumpStateArgs dump_args{"
        [=[CompressAndDumpStateArgs dump_args{
        .disc = enhanced::saves::mountedDisc.load(),]=]
        # F8 can follow an asynchronous F5. Check the published file after
        # pending saves drain, before replacing any live state or undo buffer.
        "s_compress_and_dump_thread.WaitForCompletion();\n\n  auto& movie = system.GetMovie();"
        [=[s_compress_and_dump_thread.WaitForCompletion();
  enhanced::saves::DiscRestore restore;
  if (enhanced::saves::enabled)
  {
    if (const char* error = restore.prepare(filename))
    {
      std::fprintf(stderr, "[enhanced] State restore rejected. %s\n", error);
      Core::DisplayMessage(error, 5000);
      return;
    }
  }

  auto& movie = system.GetMovie();]=]
        "loaded_successfully = LoadFromBuffer(system, buffer);"
        [=[loaded_successfully = LoadFromBuffer(system, buffer);
      if (loaded_successfully)
        restore.commit(system);]=]
        "if (!f.IsGood())\n    Core::DisplayMessage(\"Failed to write state file\", 2000);"
        [=[if (enhanced::saves::enabled)
  {
    static_assert(offsetof(StateHeaderLegacy, reserved2) == enhanced::saves::DiscOffset);
    const auto tag = enhanced::saves::discTag(save_args.disc);
    static_assert(sizeof(StateHeaderLegacy::reserved2) == tag.size());
    const bool good = f.IsGood() && (save_args.disc == 1 || save_args.disc == 2) &&
                      f.Seek(enhanced::saves::DiscOffset, File::SeekOrigin::Begin) &&
                      f.WriteBytes(tag.data(), tag.size()) && f.Flush();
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

# Finish the requested screenshot before testing IsFrameDumping again.
# Otherwise a worker that has not consumed the request yet can enqueue
# the intervening frame under the next screenshot's name.
function(enhanced_frame_comparison)
    enhanced_source(videocommon VideoCommon/FrameDumper.cpp
        c2104316edf52c265dc220a5ab7eabd9dcf29724567c91ced4763482ea238834 cstdlib
        "  m_frame_dump_needs_flush = false;"
        [=[  m_frame_dump_needs_flush = false;
  if (std::getenv("RISING_SUN_CAPTURE_UPDATE") && std::getenv("RISING_SUN_OFFSCREEN"))
    FinishFrameData();]=])
endfunction()
cmake_language(DEFER CALL enhanced_frame_comparison)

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
        "[NSApp setActivationPolicy:NSApplicationActivationPolicyRegular];"
        [=[const bool offscreen = enhanced::play::session && enhanced::play::session->testing &&
      std::getenv("RISING_SUN_OFFSCREEN");
  [NSApp setActivationPolicy:offscreen ? NSApplicationActivationPolicyAccessory :
                                     NSApplicationActivationPolicyRegular];]=]
        [=[@implementation AppDelegate]=]
        [=[@implementation AppDelegate
// The runtime owns the event loop. Let it drain audio and state writes
// before returning from main, including on a Dock or Apple-event quit.
- (NSApplicationTerminateReply)applicationShouldTerminate:(NSApplication*)sender
{
  if (!enhanced::play::session)
    return NSTerminateNow;
  if (enhanced::play::session->featureTest)
    std::fprintf(stderr, "[options] orderly_quit=1\n");
  [(Application*)sender shutdown];
  return NSTerminateCancel;
}]=]
        [=[@"Paused — Misc > Toggle pause to resume"]=]
        [=[(enhanced::play::session ? @"Paused" : @"Paused — Misc > Toggle pause to resume")]=]
        [=[[m_window makeKeyAndOrderFront:NSApp];
  [m_window makeMainWindow];
  [NSApp activateIgnoringOtherApps:YES];]=]
        [=[if (enhanced::play::session && enhanced::play::session->testing)
  {
    if (offscreen)
    {
      m_window.alphaValue = 0;
      m_window.ignoresMouseEvents = YES;
    }
    [m_window orderBack:nil];
  }
  else
  {
    [m_window makeKeyAndOrderFront:NSApp];
    [m_window makeMainWindow];
    [NSApp activateIgnoringOtherApps:YES];
  }]=])
    set_source_files_properties("${CMAKE_BINARY_DIR}/enhanced_PlatformMacos.mm"
        TARGET_DIRECTORY moderngekko PROPERTIES COMPILE_OPTIONS "-fobjc-arc")
endfunction()
cmake_language(DEFER CALL enhanced_pause_title)

# Enhanced receives gamepad input through GameController and hotplug
# notifications in AppKit. Leave SDL's separate device loop to Classic.
function(enhanced_input)
    # Forward the original port motor commands to the AppKit controller.
    # Keep the host's configured output path intact, including Classic.
    enhanced_source(core Core/HW/GCPad.cpp
        4fde53bf33c8c24bae506dc560246df988e033022ddff45e13421eb1e947cf20 Play.hpp
        [=[  static_cast<GCPad*>(s_config.GetController(pad_num))->SetOutput(strength);]=]
        [=[  if (auto* session = enhanced::play::session)
    session->setMotor(pad_num, strength);
  static_cast<GCPad*>(s_config.GetController(pad_num))->SetOutput(strength);]=]
        [=[  static_cast<GCPad*>(s_config.GetController(pad_num))->SetOutput(0.0);]=]
        [=[  if (auto* session = enhanced::play::session)
    session->setMotor(pad_num, 0.0);
  static_cast<GCPad*>(s_config.GetController(pad_num))->SetOutput(0.0);]=])
    enhanced_source(inputcommon InputCommon/ControllerInterface/ControllerInterface.cpp
        380b8111dfe886d5db759306bc5bcf58b8b022a9426dc6ff2aa77d23636ed1d6 Play.hpp
        "m_input_backends.emplace_back(ciface::SDL::CreateInputBackend(this));"
        [=[if (!enhanced::play::session)
    m_input_backends.emplace_back(ciface::SDL::CreateInputBackend(this));]=])
endfunction()
cmake_language(DEFER CALL enhanced_input)

function(enhanced_menu_quad)
    enhanced_source(videocommon VideoCommon/VertexManagerBase.cpp
        11d6fda5df32082bf08cbc008ff9a2adfdeffcc0331aec4b6c5d7a18dcb1a477 Presentation.hpp
        [=[const auto used_textures = UsedTextures();]=]
        [=[const auto used_textures = UsedTextures();
  enhanced::presentation::Planes media;
  const bool check_media = enhanced::play::session && !enhanced::play::session->single &&
      !enhanced::play::session->pausedView && enhanced::play::session->filterMedia &&
      !g_ActiveConfig.bGraphicMods && xfmem.projection.type == ProjectionType::Orthographic &&
      m_index_generator.GetNumVerts() == 4;]=]
        [=[if (!cache_entry)
          continue;
        const float custom_tex_scale]=]
        [=[if (!cache_entry)
          continue;
        if (check_media && i < media.source.size() && !cache_entry->IsCopy() && !cache_entry->is_custom_tex &&
            cache_entry->GetWidth() == cache_entry->native_width &&
            cache_entry->GetHeight() == cache_entry->native_height)
          media.source[i] = {cache_entry->native_width, cache_entry->native_height};
        const float custom_tex_scale]=]
        [=[g_texture_cache->BindTextures(used_textures, samplers);]=]
        [=[using enhanced::presentation::Media;
    auto pass = check_media ? media.classify(used_textures.m_val) : Media::None;
    if (pass == Media::Movie &&
        (bpmem.genMode.numtevstages != 4 || bpmem.genMode.numindstages != 4))
      pass = Media::None;
    if (pass != Media::None)
    {
      enhanced::presentation::filtered = 0;
      enhanced::presentation::binding = pass;
    }
    g_texture_cache->BindTextures(used_textures, samplers);
    if (pass != Media::None)
    {
      enhanced::presentation::binding = Media::None;
      if (pass == Media::Movie && enhanced::presentation::filtered != 7)
      {
        // A partial allocation must fall back to all three original planes.
        g_texture_cache->BindTextures(used_textures, samplers);
        pass = Media::None;
      }
    }
    enhanced::presentation::MovieCoordinates coords(bpmem.tevind, pixel_shader_manager,
                                                   pass == Media::Movie);]=]
        "vertex_shader_manager.SetConstants(texture_names, xf_state_manager);"
        [=[vertex_shader_manager.SetConstants(texture_names, xf_state_manager);
  if (enhanced::play::session && enhanced::play::session->wide &&
      xfmem.projection.type == ProjectionType::Orthographic && xfmem.projection.rawProjection[4] < 0)
  {
    const auto& decl = VertexLoaderManager::GetCurrentVertexFormat()->GetVertexDeclaration();
    const auto count = m_index_generator.GetNumVerts();
    if (decl.stride == 24 && decl.position.enable && decl.position.type == ComponentFormat::Float &&
        decl.position.offset == 0 && decl.position.components == 3 && decl.colors[0].enable &&
        decl.colors[0].offset == 12 && decl.texcoords[0].enable && decl.texcoords[0].offset == 16 &&
        decl.texcoords[0].type == ComponentFormat::Float && decl.texcoords[0].components == 2 &&
        m_cur_buffer_pointer - m_base_buffer_pointer == 24 * count)
    {
      enhanced::presentation::anchorHud(*enhanced::play::session, m_base_buffer_pointer, count);
    }
  }
  if (enhanced::play::session &&
      (enhanced::play::session->pausedView || enhanced::play::session->wide ||
       enhanced::presentation::panel.bottom > 0 || enhanced::presentation::dialogue.bottom > 0) &&
      xfmem.projection.type == ProjectionType::Orthographic &&
      m_index_generator.GetNumVerts() == 4)
  {
    const auto& decl = VertexLoaderManager::GetCurrentVertexFormat()->GetVertexDeclaration();
    if (xfmem.projection.rawProjection[4] < 0 && decl.stride == 16 &&
        decl.position.enable && decl.position.type == ComponentFormat::Float &&
        decl.position.offset == 0 && decl.position.components == 3 && decl.colors[0].enable &&
        decl.colors[0].offset == 12 && !decl.texcoords[0].enable &&
        m_cur_buffer_pointer - m_base_buffer_pointer == 64)
      enhanced::presentation::widenFlash(*enhanced::play::session, m_base_buffer_pointer);
    if (decl.stride == 24 && decl.position.enable && decl.position.type == ComponentFormat::Float &&
        decl.position.offset == 0 && decl.position.components >= 2 && decl.colors[0].enable &&
        decl.texcoords[0].enable && m_cur_buffer_pointer - m_base_buffer_pointer == 4 * decl.stride)
    {
      if (enhanced::play::session->pausedView)
        enhanced::play::widenPauseShade(*enhanced::play::session, m_base_buffer_pointer,
                                        decl.colors[0].offset);
      else if (!enhanced::presentation::fitSubtitle(enhanced::presentation::dialogue,
                                                   m_base_buffer_pointer, decl.colors[0].offset) &&
               enhanced::presentation::expandPanel(enhanced::presentation::panel,
                                                  m_base_buffer_pointer, decl.colors[0].offset) &&
               enhanced::play::session->featureTest)
        std::fprintf(stderr, "[options] popup=1 bottom=%.0f\n", enhanced::presentation::panel.bottom);
    }
  }]=])
endfunction()
cmake_language(DEFER CALL enhanced_menu_quad)

# ARM64 asks about the destination of each block. Consult the same live
# table as the static dispatcher on the verified Enhanced RAM path.
function(enhanced_yield)
    enhanced_source(core Core/PowerPC/JitArm64/JitAsm.cpp
        b4171a9b72ef2c82da5d9626130ce05a12bafee94cc39bedd7739d0da2cf84fe Dispatch.hpp
        "    ABI_CallFunction(&StaticRecompShouldYieldAt, DISPATCHER_PC);"
        [=[    // The dispatcher can be generated before the static module is routed.
    // Read the CPU-owned activation byte at execution time. W0 == 0 rejoins
    // the original spill and branch, preserving PC and timing on every exit.
    const bool fast_yield = enhanced::dispatch::enabled && !enable_debugging && !IsProfilingEnabled();
    FixupBranch routed;
    if (fast_yield)
    {
      LDRB(IndexType::Unsigned, ARM64Reg::W8, ARM64Reg::X8,
           MOVPage2R(ARM64Reg::X8, &enhanced::dispatch::active));
      const FixupBranch inactive = CBZ(ARM64Reg::W8);
      MOVI2R(ARM64Reg::W8, enhanced::dispatch::FirstChunk);
      SUB(ARM64Reg::W8, DISPATCHER_PC, ARM64Reg::W8);
      LSR(ARM64Reg::W8, ARM64Reg::W8, 12);
      CMP(ARM64Reg::W8, static_cast<u32>(enhanced::dispatch::NeedsYieldCheck.size()));
      const FixupBranch outside = B(CC_HS);
      MOVP2R(ARM64Reg::X9, enhanced::dispatch::NeedsYieldCheck.data());
      LDRB(ARM64Reg::W0, ARM64Reg::X9, ARM64Reg::X8);
      routed = CBZ(ARM64Reg::W0);
      SetJumpTarget(outside);
      SetJumpTarget(inactive);
    }
    ABI_CallFunction(&StaticRecompShouldYieldAt, DISPATCHER_PC);
    if (fast_yield)
      SetJumpTarget(routed);]=])
    enhanced_source(core Core/PowerPC/StaticRecomp/StaticRecompCore.cpp
        15fd513a3c03c4031b02f99a726211edbd5c2de52e2e166e80398ffc8a5e9234 Dispatch.hpp
        "  g_static_recomp_core = this;"
        [=[  enhanced::dispatch::active = false;
  g_static_recomp_core = this;]=]
        "if (m_module_active && DispatchableAt(address))"
        [=[if (enhanced::dispatch::active && m_module_active && !m_has_rel_modules &&
      !m_module_source.host_call_contains && m_forced_fallback_ranges.empty() &&
      address - 0x80000000u < m_lookup_ram_size)
  {
    const auto i = (address - 0x80000000u) >> 2;
    if (i < m_chunk_lookup_table.size())
    {
      const int chunk = m_chunk_lookup_table[i];
      if (chunk < 0)
        return false;
      if (m_chunk_state[chunk] == CHUNK_VERIFIED)
        return true;
    }
  }
  if (m_module_active && DispatchableAt(address))]=])
endfunction()
cmake_language(DEFER CALL enhanced_yield)

function(enhanced_xfb)
    enhanced_source(videocommon VideoCommon/TextureCacheBase.cpp
        fd24659fb68b5114d4d37284771af0c0193e73c17a3ebc2745daf3039142d832 Xfb.hpp
        [=[#include "VideoCommon/TextureCacheBase.h"]=]
        [=[#include "VideoCommon/TextureCacheBase.h"
#include "Motion.hpp"
#include "EaglScanout.hpp"]=]
        [=[void TextureCacheBase::Invalidate()
{]=]
        [=[void TextureCacheBase::Invalidate()
{
  enhanced::eagl::videoFrames() = {};]=]
        [=[bool TextureCacheBase::Initialize()
{]=]
        [=[bool TextureCacheBase::Initialize()
{
  // Expose only compatibility bookkeeping to native scanout.
  enhanced::eagl::registerFrame = [](TextureCacheBase& pool, enhanced::eagl::Cache& owner,
                                      unsigned address) {
    return enhanced::eagl::scanOut(owner, address,
        [&](TCacheEntry& entry) {
          entry.textures_by_hash_iter = pool.m_textures_by_hash.end();
          entry.id = pool.m_last_entry_id++;
        },
        pool.FindOverlappingTextures(address, enhanced::eagl::FifoWindow::Size),
        [&](auto it) { return pool.InvalidateTexture(it, true); }, pool.m_textures_by_address);
  };]=]
        "  RcTcacheEntry entry;
  if (copy_to_vram)"
        [=[  if (auto* s = enhanced::play::session; s && s->profiling)
    std::fprintf(stderr, "[eagl-copy] update=%u xfb=%u ram=%u vram=%u depth=%u fmt=%u "
                 "half=%u width=%u height=%u stride=%u addr=%u access=%u\n",
                 s->logical.load(), unsigned(is_xfb_copy), unsigned(copy_to_ram), unsigned(copy_to_vram),
                 unsigned(is_depth_copy), unsigned(dstFormat), unsigned(scaleByHalf), width, height,
                 dstStride, dstAddr, unsigned(g_ActiveConfig.bEFBAccessEnable));
  auto* native = is_xfb_copy && !copy_to_ram && !scaleByHalf &&
          g_backend_info.api_type == APIType::Metal && !g_ActiveConfig.bGraphicMods ?
          enhanced::eagl::publishing : nullptr;
  if (native && (!native->stream.direct || native->stream.submitted == native->stream.outputs))
    native = nullptr;
  if (native)
  {
    scaled_tex_w = native->target.width;
    scaled_tex_h = native->target.height;
  }
  RcTcacheEntry entry;
  if (copy_to_vram)]=]
        [=[      CopyEFBToCacheEntry(entry, is_depth_copy, srcRect, scaleByHalf, linear_filter, dstFormat,]=]
        [=[      if (native)
      {
        if (enhanced::eagl::publishXFB(*native->scene, *entry))
          ++native->stream.outputs;
        else
          ++native->stream.failures;
      }
      else
      {
        enhanced::motion::copyingDisplay = is_xfb_copy;
        CopyEFBToCacheEntry(entry, is_depth_copy, srcRect, scaleByHalf, linear_filter, dstFormat,]=]
        [=[                          isIntensity, gamma, clamp_top, clamp_bottom,
                          GetVRAMCopyFilterCoefficients(filter_coefficients));]=]
        [=[                            isIntensity, gamma, clamp_top, clamp_bottom,
                            GetVRAMCopyFilterCoefficients(filter_coefficients));
        enhanced::motion::copyingDisplay = false;
      }]=]
        [=[  AbstractTexture* src_texture =
      is_depth_copy ? g_framebuffer_manager->ResolveEFBDepthTexture(framebuffer_rect) :
                      g_framebuffer_manager->ResolveEFBColorTexture(framebuffer_rect);]=]
        [=[  unsigned fade_weight = 0;
  RcTcacheEntry fade_source;
  if (enhanced::motion::copyingDisplay && enhanced::play::session)
  {
    const auto& session = *enhanced::play::session;
    using Window = enhanced::eagl::FifoWindow;
    fade_source = enhanced::eagl::videoFrames().fadeFrame(session.logical, session.motionEpoch,
        !is_depth_copy && !scale_by_half &&
        src_rect == MathUtil::Rectangle<int>(0, 0, Window::Width, Window::Height), fade_weight);
  }
  AbstractTexture* src_texture = fade_source ? fade_source->texture.get() :
      is_depth_copy ? g_framebuffer_manager->ResolveEFBDepthTexture(framebuffer_rect) :
                      g_framebuffer_manager->ResolveEFBColorTexture(framebuffer_rect);]=]
        [=[  uniforms.padding = 0;]=]
        [=[  if (fade_source)
  {
    // A native image already covers the complete visible rectangle.
    uniforms.src_left = uniforms.src_top = uniforms.clamp_top = 0.f;
    uniforms.src_width = uniforms.src_height = uniforms.clamp_bottom = 1.f;
    uniforms.filter_coefficients = {0, fade_weight, 0};
  }
  uniforms.padding = 0;]=]
        [=[      UninitializeXFBMemory(dst, dstStride, bytes_per_row, num_blocks_y);]=]
        [=[      if (enhanced::dispatch::enabled)
        enhanced::xfb::fill(dst, dstStride, bytes_per_row, num_blocks_y);
      else
        UninitializeXFBMemory(dst, dstStride, bytes_per_row, num_blocks_y);]=])
endfunction()
cmake_language(DEFER CALL enhanced_xfb)

# Observe existing Metal waits and command completions without adding fences.
function(enhanced_metal_timing)
    enhanced_source(videocommon VideoCommon/PerformanceMetrics.cpp
        c7dc0f42419a3135c2d45ceb52b767378b6f0f6a646623a7e0360492d84e3707 Motion.hpp
        [=[        ImGui::TextColored(ImVec4(r, g, b, 1.0f), "FPS:%7.2lf", fps);]=]
        [=[      {
        int shown = enhanced::motion::shownTenths.load();
        if (shown && enhanced::motion::requested())
          ImGui::TextColored(ImVec4(r, g, b, 1.0f), "Display %.1f / Game %.1f FPS", shown * 0.1, fps);
        else
          ImGui::TextColored(ImVec4(r, g, b, 1.0f), "FPS:%7.2lf", fps);
      }]=])
    # Keep the VI clock and source selection. Supported frames bypass
    # backend utility drawing, backbuffer binding and presentation.
    enhanced_source(videocommon VideoCommon/Present.cpp
        24a30dd28073f7a3cf84c6efb27447ff5ac08fdcb9c2bcd0107711afc7978793 Screen.hpp
        [=[#include "Present.h"]=]
        [=[#include "VideoCommon/Present.h"
#include <imgui.h>
#include "EaglScanout.hpp"]=]
        [=[    m_xfb_entry =
        g_texture_cache->GetXFBTexture(xfb_addr, fb_width, fb_height, fb_stride, &m_xfb_rect);]=]
        [=[    m_xfb_entry = enhanced::eagl::fetchFrame(xfb_addr, fb_width, fb_height, fb_stride, &m_xfb_rect);
    if (!m_xfb_entry)
      m_xfb_entry =
          g_texture_cache->GetXFBTexture(xfb_addr, fb_width, fb_height, fb_stride, &m_xfb_rect);]=]
        [=[  g_vertex_manager->Flush();

  UpdateDrawRectangle();]=]
        [=[  bool finalized = false, compared = false, equal = false;
  std::optional<enhanced::motion::ScreenLayout> layout;
  auto reference = [&] {
  g_vertex_manager->Flush();
  UpdateDrawRectangle();]=]
        [=[    RenderXFBToScreen(render_target_rc, m_xfb_entry->texture.get(), render_source_rc);]=]
        [=[    if (layout)
    {
      const auto& a = render_source_rc;
      const auto& b = render_target_rc;
      compared = true;
      equal = layout->source == enhanced::motion::ScreenRect{a.left, a.top, a.right, a.bottom} &&
              layout->target == enhanced::motion::ScreenRect{b.left, b.top, b.right, b.bottom};
    }
    RenderXFBToScreen(render_target_rc, m_xfb_entry->texture.get(), render_source_rc);]=]
        [=[    m_onscreen_ui->Finalize();]=]
        [=[    if (!finalized)
      m_onscreen_ui->Finalize();]=]
        [=[  // Present to the window system.]=]
        [=[  };
  bool standalone = false;
  const auto serial = enhanced::eagl::videoFrames().presentation(m_xfb_entry);
  if (serial && !m_surface_changed.IsSet() && !m_surface_resized.IsSet() &&
      g_backend_info.api_type == APIType::Metal)
  {
    if (auto source = enhanced::motion::screenSource(serial))
      layout = enhanced::eagl::outputLayout(*source, m_backbuffer_width, m_backbuffer_height,
          Core::System::GetInstance().GetVideoInterface().GetAspectRatio());
  }
  if (layout)
  {
    if (m_onscreen_ui)
    {
      m_onscreen_ui->Finalize();
      finalized = true;
    }
    standalone = enhanced::motion::composeScreen(serial, *layout,
        finalized ? ImGui::GetDrawData() : nullptr, reference);
  }
  if (!standalone)
    reference();
  else
  {
    const auto& dst = layout->viewport;
    m_target_rectangle = {dst.x, dst.y, dst.right, dst.bottom};
    g_Config.fAspectRatioHackW = g_Config.fAspectRatioHackH = 1;
    g_controller_interface.SetAspectRatioAdjustment(layout->inputScale);
  }

  // Present to the window system.]=]
        [=[      const auto present_time = GetUpdatedPresentationTime(present_info->intended_present_time);]=]
        [=[      const auto due = present_info->intended_present_time;
      const auto present_time = standalone ?
          enhanced::motion::screenDeadline(Clock::now(), due, m_presentation_time_offset,
              g_ActiveConfig.bImmediateXFB || Config::Get(Config::MAIN_RUSH_FRAME_PRESENTATION),
              Config::Get(Config::MAIN_SMOOTH_EARLY_PRESENTATION)) :
          GetUpdatedPresentationTime(due);]=]
        [=[    g_gfx->PresentBackbuffer();
  }

  if (m_xfb_entry)]=]
        [=[    if (standalone)
    {
      enhanced::motion::submitScreen(*layout, present_info != nullptr, compared, equal);
    }
    else
      g_gfx->PresentBackbuffer();
  }

  // Enhanced owns the window. The host resize callback here is a no-op.
  if (!standalone && m_xfb_entry)]=]
        [=[  g_gfx->EndUtilityDrawing();]=]
        [=[  if (!standalone)
    g_gfx->EndUtilityDrawing();]=])
    target_link_libraries(videometal PRIVATE imgui)
    enhanced_source(videometal VideoBackends/Metal/MTLGfx.mm
        4321849065052be71571541050e4d64205f7a1adb5dfab42ad9b9618f48ca948 MetalTiming.hpp
        [=[#include "VideoBackends/Metal/MTLGfx.h"]=]
        [=[#include "VideoBackends/Metal/MTLGfx.h"
#include "DisplayMetal.hpp"
#include "Eagl.hpp"]=]
        "Metal::Gfx::Gfx(MRCOwned<CAMetalLayer*> layer)"
        [=[#include "ScreenOutput.hpp"

Metal::Gfx::Gfx(MRCOwned<CAMetalLayer*> layer)]=]
        [=[Metal::Gfx::~Gfx() = default;]=]
        [=[Metal::Gfx::~Gfx() { enhanced::motion::setSurface(nil); }]=]
        [=[  if (g_presenter)
    g_presenter->SetBackbuffer(info);]=]
        [=[  enhanced::motion::setSurface(m_layer);
  if (g_presenter)
    g_presenter->SetBackbuffer(info);]=]
        [=[    CheckForSurfaceChange();
    CheckForSurfaceResize();]=]
        [=[    // An offscreen comparison or unsupported UI may already have a slot.
    if (auto* slot = enhanced::motion::display.writing)
    {
      m_backbuffer->UpdateBackbufferTexture(slot->real);
      SetAndClearFramebuffer(m_backbuffer.get(), clear_color);
      return true;
    }
    CheckForSurfaceChange();
    CheckForSurfaceResize();]=]
        [=[m_drawable = MRCRetain([m_layer nextDrawable]);]=]
        [=[if (auto image = enhanced::motion::display.begin(m_layer))
    {
      m_backbuffer->UpdateBackbufferTexture(image);
      SetAndClearFramebuffer(m_backbuffer.get(), clear_color);
      return true;
    }
    { enhanced::perf::Timer timer(enhanced::perf::local.drawable); m_drawable = MRCRetain([m_layer nextDrawable]); }]=]
        [=[    if (m_drawable)
    {]=]
        [=[    if (enhanced::motion::display.writing)
    {
      m_backbuffer->UpdateBackbufferTexture(nullptr);
      enhanced::motion::display.submitted(g_state_tracker->GetRenderCmdBuf());
      g_state_tracker->FlushEncoders();
      enhanced::motion::display.submit(g_queue, m_layer);
      return;
    }
    if (m_drawable)
    {
      if (auto *s = enhanced::play::session; s && s->profiling)
        enhanced::motion::observe(m_drawable, s->logical, false, true);]=]
        [=[auto lib = MRCTransfer([g_device newLibraryWithSource:]=]
        [=[enhanced::perf::Timer timer(enhanced::perf::local.compile);
      auto lib = MRCTransfer([g_device newLibraryWithSource:]=])
    enhanced_source(videometal VideoBackends/Metal/MTLObjectCache.mm
        cf2fd49ebfcbe0699c086e7078bb5b98ad777bd1c00a26f16896e6feab6043c7 MetalTiming.hpp
        [=[#include "VideoBackends/Metal/MTLObjectCache.h"]=]
        [=[#include "VideoBackends/Metal/MTLObjectCache.h"
#include "ParticlesMetal.hpp"
#include "MaterialsMetal.hpp"
#include "SkinMetal.hpp"
#include "Play.hpp"]=]
        [=[  std::array<u32, 3> m_pipeline_counter;]=]
        [=[  enhanced::particles::Library particles;
  enhanced::materials::Library materials;
  enhanced::skin::Library skin;
  std::array<u32, 3> m_pipeline_counter;]=]
        [=[      MTLRenderPipelineReflection* reflection = nullptr;
      id<MTLRenderPipelineState> pipe =
          [g_device newRenderPipelineStateWithDescriptor:desc
                                                 options:MTLPipelineOptionArgumentInfo
                                              reflection:&reflection
                                                   error:&err];]=]
        [=[      enhanced::perf::Timer timer(enhanced::perf::local.compile);
      MTLRenderPipelineReflection* reflection = nullptr;
      id<MTLFunction> fast = nil;
      if (enhanced::play::session && config.usage == AbstractPipelineUsage::GX &&
          config.pixel_shader && !std::getenv("RISING_SUN_NO_NATIVE_OPT") &&
          enhanced::particles::match(static_cast<const Shader*>(config.pixel_shader)->GetMSL()))
        fast = particles.compile(g_device);
      const bool particle = fast != nil;
      id<MTLFunction> skinVS = nil;
      if (enhanced::play::session && config.usage == AbstractPipelineUsage::GX &&
          !std::getenv("RISING_SUN_NO_NATIVE_RENDERER"))
      {
        if (!fast && config.pixel_shader && !std::getenv("RISING_SUN_NO_NATIVE_OPT"))
          fast = materials.compile(g_device, static_cast<const Shader*>(config.pixel_shader)->GetMSL());
        if (config.vertex_shader)
          skinVS = skin.match(g_device, static_cast<const Shader*>(config.vertex_shader)->GetMSL());
      }
      auto pipe = enhanced::skin::pipeline(desc, skinVS, reflection, err, [&] {
        return enhanced::particles::pipeline(desc, fast, reflection, err, [&] {
          auto result = [g_device newRenderPipelineStateWithDescriptor:desc
                                                              options:MTLPipelineOptionArgumentInfo
                                                           reflection:&reflection
                                                                error:&err];
          if (fast && !particle && desc.Get().fragmentFunction == fast)
            materials.built(fast, result, err);
          if (particle && enhanced::play::session->profiling)
            std::fprintf(stderr, "[particles] native=%d\n", desc.Get().fragmentFunction == fast && result && !err);
          return result;
        });
      });]=])
    enhanced_source(videometal VideoBackends/Metal/MTLStateTracker.mm
        79f8f187dd10b4776090b0b7bf9c1d727f0a9657bcd46c126c93aaeb87d44040 MetalTiming.hpp
        [=[#include "VideoBackends/Metal/MTLStateTracker.h"]=]
        [=[#include "VideoBackends/Metal/MTLStateTracker.h"
#include "MediaMetal.hpp"
#include "Batch.hpp"
#include "MaterialsMetal.hpp"
#include "SceneMetal.hpp"]=]
        [=[  if (m_current_perf_query)
    [descriptor setVisibilityResultBuffer:m_current_perf_query->buffer];]=]
        [=[  enhanced::motion::sceneQueue.beforeWrite(m_current_render_cmdbuf, descriptor);
  enhanced::motion::scene.begin(descriptor, g_framebuffer_manager &&
      m_current_framebuffer == g_framebuffer_manager->GetEFBFramebuffer());
  if (m_current_perf_query)
    [descriptor setVisibilityResultBuffer:m_current_perf_query->buffer];]=]
        [=[    [m_current_render_encoder endEncoding];
    m_current_render_encoder = nullptr;]=]
        [=[    [m_current_render_encoder endEncoding];
    enhanced::motion::scene.finish(m_current_render_cmdbuf);
    m_current_render_encoder = nullptr;]=]
        [=[  if (idx < std::size(m_current.vertex_buffers)]=]
        [=[  if (idx == 1)
    enhanced::motion::scene.vo = offset;
  if (idx < std::size(m_current.vertex_buffers)]=]
        [=[  if (idx < std::size(m_current.fragment_buffers)]=]
        [=[  if (idx == 0)
    enhanced::motion::scene.po = offset;
  if (idx < std::size(m_current.fragment_buffers)]=]
        [=[  [m_current_render_encoder drawPrimitives:]=]
        [=[  if (enhanced::play::session && m_state.render_pipeline->Usage() == AbstractPipelineUsage::GX &&
      m_state.render_pipeline->UsesVertexBuffer(3))
    enhanced::skin::bind(m_current_render_encoder, Core::System::GetInstance().GetVertexShaderManager().constants,
                         num_vertices);
  if (auto& scene = enhanced::motion::scene; scene.pass)
    scene.record(m_current, m_state, Core::System::GetInstance().GetVertexShaderManager().constants,
                 base_vertex, 0, num_vertices, false, 0);
  [m_current_render_encoder drawPrimitives:]=]
        [=[  [m_current_render_encoder drawIndexedPrimitives:]=]
        [=[  enhanced::materials::submitted(m_current.pipeline, num_indices);
  if (enhanced::play::session && m_state.render_pipeline->Usage() == AbstractPipelineUsage::GX &&
      m_state.render_pipeline->UsesVertexBuffer(3))
    enhanced::skin::bind(m_current_render_encoder, Core::System::GetInstance().GetVertexShaderManager().constants,
                         num_indices);
  if (auto& scene = enhanced::motion::scene; scene.pass)
    scene.record(m_current, m_state, Core::System::GetInstance().GetVertexShaderManager().constants,
                 base_vertex, base_index, num_indices, true, enhanced::batch::paletteSize());
  [m_current_render_encoder drawIndexedPrimitives:]=]
        [=[Metal::StateTracker::~StateTracker()
{
  FlushEncoders();]=]
        [=[Metal::StateTracker::~StateTracker()
{
  FlushEncoders();
  enhanced::motion::sceneQueue.drain();
  enhanced::motion::scene.reset();
  enhanced::presentation::filter = {};]=]
        [=[  if (m_state.textures[idx] != texture)]=]
        [=[  if (enhanced::presentation::binding != enhanced::presentation::Media::None)
  {
    auto& filter = enhanced::presentation::filter;
    if (auto dst = filter.prepare(texture, idx, g_ActiveConfig.iEFBScale))
    {
      BeginComputePass();
      filter.encode(m_current_compute_encoder, texture, dst);
      EndRenderPass();
      texture = dst;
      enhanced::presentation::filtered |= 1u << idx;
    }
  }
  if (m_state.textures[idx] != texture)]=]
        [=[  [m_current_render_cmdbuf commit];]=]
        [=[  enhanced::motion::sceneQueue.commit(m_current_render_cmdbuf);]=]
        [=[  m_current_compute_encoder = MRCRetain([GetRenderCmdBuf() computeCommandEncoder]);]=]
        [=[  enhanced::motion::sceneQueue.barrier(m_current_render_cmdbuf);
  m_current_compute_encoder = MRCRetain([GetRenderCmdBuf() computeCommandEncoder]);]=]
        [=[  EndRenderPass();
  auto color0 = [[m_resolve_pass_desc colorAttachments] objectAtIndexedSubscript:0];]=]
        [=[  EndRenderPass();
  enhanced::motion::sceneQueue.barrier(m_current_render_cmdbuf);
  auto color0 = [[m_resolve_pass_desc colorAttachments] objectAtIndexedSubscript:0];]=]
        [=[[m_last_render_cmdbuf waitUntilCompleted];]=]
        [=[{ enhanced::perf::Timer timer(enhanced::perf::local.waits); enhanced::motion::sceneQueue.waitForCommit(); [m_last_render_cmdbuf waitUntilCompleted]; }]=]
        [=[if ([buf status] == MTLCommandBufferStatusError)]=]
        [=[if (enhanced::perf::enabled && [buf status] == MTLCommandBufferStatusCompleted)
          enhanced::perf::completed([buf GPUEndTime] - [buf GPUStartTime]);
        if ([buf status] == MTLCommandBufferStatusError)]=])
    enhanced_source(videometal VideoBackends/Metal/MTLTexture.mm
        fcca51b4c765721fd242cb2f25620418bd3d98be69cbd82df1814985c7fb4ace MetalTiming.hpp
        [=[#include "VideoBackends/Metal/MTLTexture.h"]=]
        [=[#include "VideoBackends/Metal/MTLTexture.h"
#include "NativeSceneMetal.hpp"]=]
        [=[g_state_tracker->EndRenderPass();]=]
        [=[g_state_tracker->EndRenderPass();
    if (!enhanced::motion::sceneQueue.pending.empty())
      enhanced::motion::sceneQueue.barrier(g_state_tracker->GetRenderCmdBuf());]=]
        [=[[m_wait_buffer waitUntilCompleted];]=]
        [=[{ enhanced::perf::Timer timer(enhanced::perf::local.waits); enhanced::motion::sceneQueue.waitForCommit(); [m_wait_buffer waitUntilCompleted]; }]=])
endfunction()
cmake_language(DEFER CALL enhanced_metal_timing)

# The dispatcher, register moves and module lookups run at each CPU backend
# transition. Keep the normal release flags elsewhere, including guest code.
function(release_dispatch)
    set(ppc "${CMAKE_SOURCE_DIR}/vendor/dolphin/Source/Core/Core/PowerPC")
    set_property(SOURCE
        "${CMAKE_BINARY_DIR}/classic_run.cpp"
        "${CMAKE_BINARY_DIR}/enhanced_StaticRecompCore.cpp"
        "${CMAKE_BINARY_DIR}/enhanced_StaticRecompCore_SMC.cpp"
        "${CMAKE_BINARY_DIR}/enhanced_StaticRecompCore_Sync.cpp"
        "${ppc}/ConditionRegister.cpp"
        TARGET_DIRECTORY core APPEND PROPERTY COMPILE_OPTIONS "$<$<CONFIG:Release>:-O3>")
endfunction()
cmake_language(DEFER CALL release_dispatch)

function(enhanced_audio)
    enhanced_source(core Core/HW/DSPHLE/UCodes/AX.cpp
        18a5ce8ef4220d9559447f8ae93cff578df713e4113bfe534d2b936916f6a46a SpatialAudio.hpp
        [=[  while (pb_addr)
  {
    AXBuffers buffers]=]
        [=[  auto* spatial = enhanced::audio::begin(memory.GetRAM(), memory.GetRamSizeReal());
  while (pb_addr)
  {
    AXBuffers buffers]=]
        [=[    ReadPB(memory, pb_addr, pb);]=]
        [=[    ReadPB(memory, pb_addr, pb);
    if (spatial)
      spatial->route(pb_addr, buffers.main_left, buffers.main_right);]=]
        [=[    pb_addr = HILO_TO_32(pb.next_pb);
  }]=]
        [=[    pb_addr = HILO_TO_32(pb.next_pb);
  }
  if (spatial)
    spatial->finish(m_samples_main_left, m_samples_main_right);]=]
        [=[  // Output samples clamped to 16 bits and interlaced RLRLRLRLRL...]=]
        [=[  auto* limiter = enhanced::audio::outputLimiter();
  // Output samples clamped to 16 bits and interlaced RLRLRLRLRL...]=]
        [=[    s16 left = ClampS16(m_samples_main_left[i]);
    s16 right = ClampS16(m_samples_main_right[i]);]=]
        [=[    const int l = m_samples_main_left[i], r = m_samples_main_right[i];
    const auto out = limiter ? limiter->process(l, r) : enhanced::audio::PeakLimiter::Pair{l, r};
    s16 left = ClampS16(out.left);
    s16 right = ClampS16(out.right);]=])
    enhanced_source(audiocommon AudioCommon/Mixer.cpp
        39407c86d70a20b028a7d3fd3e28169cb8fb07b88e6b9edef54139d612e42c05 AudioOutput.hpp
        [=[  constexpr u32 INDEX_HALF = 0x80000000;]=]
        [=[  auto* enhanced_dma = this == &m_mixer->m_dma_mixer ? enhanced::audio::enhancedOutput() : nullptr;
  constexpr u32 INDEX_HALF = 0x80000000;]=]
        [=[  m_granule_queue_size.store(buffer_size_granules, std::memory_order_relaxed);]=]
        [=[  const bool adaptive = enhanced_dma && enhanced_dma->supported(
      in_sample_rate, out_sample_rate, num_samples, buffer_size_granules);
  // Leave room for catch-up bursts without dropping half the queue.
  m_granule_queue_size.store(adaptive ? enhanced::audio::OutputQueue::Capacity : buffer_size_granules,
                             std::memory_order_relaxed);]=]
        [=[    const double target = static_cast<double>(]=]
        [=[    const double target = adaptive ? enhanced_dma->target(queued, m_prebuffering, num_samples) :
        static_cast<double>(]=]
        [=[    const double desired_rate = std::clamp(1.0 + 0.02 * error, 0.98, 1.02);]=]
        [=[    const double desired_rate = adaptive ? enhanced_dma->rate(error) :
        std::clamp(1.0 + 0.02 * error, 0.98, 1.02);]=]
        [=[    // This quantization method prevents accumulated error but does not do noise shaping.]=]
        [=[    if (enhanced_dma)
      enhanced::audio::protectOutput(sample.l, sample.r);
    // This quantization method prevents accumulated error but does not do noise shaping.]=])
endfunction()
cmake_language(DEFER CALL enhanced_audio)
