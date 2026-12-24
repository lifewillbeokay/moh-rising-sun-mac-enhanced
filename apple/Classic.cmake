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
    set(overlay "${CMAKE_BINARY_DIR}/classic_run.cpp")
    file(CONFIGURE OUTPUT "${overlay}" CONTENT "#include \"Worker.hpp\"\n@patched@" @ONLY)
    set_source_files_properties("${src}" TARGET_DIRECTORY core PROPERTIES HEADER_FILE_ONLY TRUE)
    set_source_files_properties("${overlay}" TARGET_DIRECTORY core PROPERTIES
        INCLUDE_DIRECTORIES "${CMAKE_CURRENT_FUNCTION_LIST_DIR}/../runtime")
    target_sources(core PRIVATE "${overlay}")
endfunction()
cmake_language(DEFER CALL classic_idle)
