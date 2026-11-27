function(probe name declaration action diagnostic)
    set(source "${WORK_DIR}/${name}/src")
    file(MAKE_DIRECTORY "${source}")
    file(WRITE "${source}/main.cpp" "int main() { return 0; }\n")
    file(WRITE "${source}/CMakeLists.txt"
        "cmake_minimum_required(VERSION 3.24)\nproject(memguard_probe LANGUAGES CXX)\n"
        "include(\"${MODULE_DIR}/LoricaMemguard.cmake\")\n${declaration}\n${action}\n")
    set(args -G "${GENERATOR}" "-DCMAKE_CXX_COMPILER=${CXX}")
    if(PLATFORM)
        list(APPEND args -A "${PLATFORM}")
    endif()
    if(TOOLSET)
        list(APPEND args -T "${TOOLSET}")
    endif()
    execute_process(COMMAND "${CMAKE_COMMAND}" -S "${source}" -B "${WORK_DIR}/${name}/out" ${args}
        ${ARGN} RESULT_VARIABLE result OUTPUT_VARIABLE out ERROR_VARIABLE err)
    string(REGEX REPLACE "[ \t\r\n]+" " " flat "${out}\n${err}")
    if(diagnostic STREQUAL "")
        if(NOT result EQUAL 0)
            message(FATAL_ERROR "${name} unexpectedly failed: ${out}\n${err}")
        endif()
    elseif(result EQUAL 0 OR NOT flat MATCHES "${diagnostic}")
        message(FATAL_ERROR "${name} did not get the required diagnostic: ${out}\n${err}")
    endif()
endfunction()

set(exe "add_executable(app main.cpp)")
probe(off "${exe}" [=[
lorica_enable_memguard(app MODE off)
foreach(property IN ITEMS SOURCES LINK_OPTIONS BUILD_RPATH INSTALL_RPATH COMPILE_OPTIONS)
    get_property(value TARGET app PROPERTY "${property}")
    if((property STREQUAL "SOURCES" AND NOT value STREQUAL "main.cpp") OR
       (NOT property STREQUAL "SOURCES" AND value))
        message(FATAL_ERROR "off changed ${property}: ${value}")
    endif()
endforeach()
]=] "")
probe(bad_mode "${exe}" "lorica_enable_memguard(app MODE Debug)" "MODE must be")
probe(inject_half "${exe}" "" "set both LORICA_MEMGUARD_EXECUTABLES and LORICA_MEMGUARD_MODE"
    "-DCMAKE_PROJECT_TOP_LEVEL_INCLUDES=${MODULE_DIR}/LoricaInject.cmake" "-DLORICA_MEMGUARD_MODE=canary")
set(inject_off "-DCMAKE_PROJECT_TOP_LEVEL_INCLUDES=${MODULE_DIR}/LoricaInject.cmake"
    "-DLORICA_MEMGUARD_EXECUTABLES=app" "-DLORICA_MEMGUARD_MODE=off")
probe(inject_off "${exe}" "" "" ${inject_off})
probe(inject_removed "${exe}" "set_property(GLOBAL PROPERTY LORICA_INJECT_MEMGUARD_TARGETS \"\")"
    "Lorica memguard: requested injection targets were removed" ${inject_off})
if(WINDOWS)
    probe(windows "${exe}" "lorica_enable_memguard(app MODE canary)" "non-off modes require Linux")
elseif(LINUX)
    foreach(kind IN ITEMS STATIC OBJECT INTERFACE)
        probe("${kind}" "add_library(app ${kind} main.cpp)"
            "lorica_enable_memguard(app MODE sampled)" "must be a locally built EXECUTABLE")
    endforeach()
    probe(missing_package "${exe}" "lorica_enable_memguard(app MODE canary)" "install the memguard component")
    probe(inject_source "${exe}" "" "injection requires an installed Lorica package"
        "-DCMAKE_PROJECT_TOP_LEVEL_INCLUDES=${MODULE_DIR}/LoricaInject.cmake"
        "-DLORICA_MEMGUARD_EXECUTABLES=app" "-DLORICA_MEMGUARD_MODE=canary")
    # An imported placeholder is sufficient for configure-time rejection probes.
    string(APPEND exe "\nadd_library(Lorica::memguard SHARED IMPORTED)\n"
        "set_target_properties(Lorica::memguard PROPERTIES IMPORTED_LOCATION \"/tmp/lorica-probe.so\")")
    foreach(flag IN ITEMS address thread leak memory hwaddress)
        probe("san_${flag}" "${exe}"
            "set(CMAKE_CXX_FLAGS \"-fsanitize=undefined,${flag}\")\nlorica_enable_memguard(app MODE canary)"
            "incompatible sanitizer or static link")
    endforeach()
    probe(static "${exe}" "lorica_enable_memguard(app MODE canary)\ntarget_link_options(app PRIVATE -static)"
        "incompatible sanitizer or static link")
    probe(transitive "${exe}" [=[
lorica_enable_memguard(app MODE canary)
add_library(flags INTERFACE)
target_compile_options(flags INTERFACE "$<$<CONFIG:Debug>:-fsanitize=address>")
target_link_libraries(app PRIVATE flags)
]=] "incompatible sanitizer or static link")
endif()
