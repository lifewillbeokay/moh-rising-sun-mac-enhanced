# Loaded by CMAKE_PROJECT_ModernGekko_INCLUDE. Add our Mac frontend to the
# pinned runtime's build without changing the dependency's working tree.
function(add_rising_sun)
    get_filename_component(port "${CMAKE_CURRENT_FUNCTION_LIST_DIR}/.." ABSOLUTE)
    add_executable(RisingSun "${port}/apple/Main.mm" "${port}/runtime/Classic.cpp")
    target_compile_features(RisingSun PRIVATE cxx_std_23)
    target_compile_definitions(RisingSun PRIVATE _ARCH_64=1 _M_ARM_64=1)
    target_include_directories(RisingSun PRIVATE "${port}/runtime"
        "${CMAKE_SOURCE_DIR}/vendor/dolphin/Source/Core"
        "${CMAKE_SOURCE_DIR}/vendor/dolphin/GXRuntime/include")
    target_link_libraries(RisingSun PRIVATE ModernGekko::Runtime core uicommon
        "-framework Foundation" "-framework AppKit")
    set_source_files_properties("${port}/apple/Main.mm" PROPERTIES COMPILE_OPTIONS "-fobjc-arc")
    set_target_properties(RisingSun PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/classic")
endfunction()
cmake_language(DEFER CALL add_rising_sun)
