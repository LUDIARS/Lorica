cmake_minimum_required(VERSION 3.24)

function(expect_result name diagnostic)
    execute_process(COMMAND ${ARGN}
        RESULT_VARIABLE result OUTPUT_VARIABLE out ERROR_VARIABLE err)
    string(REGEX REPLACE "[ \t\r\n]+" " " flat "${out}\n${err}")
    if(diagnostic STREQUAL "")
        if(NOT result EQUAL 0)
            message(FATAL_ERROR "${name} unexpectedly failed: ${flat}")
        endif()
    elseif(result EQUAL 0 OR NOT flat MATCHES "${diagnostic}")
        message(FATAL_ERROR "${name} did not receive '${diagnostic}': ${flat}")
    endif()
endfunction()

function(configure name declaration diagnostic)
    set(source "${WORK_DIR}/${name}/src")
    file(MAKE_DIRECTORY "${source}/child")
    file(WRITE "${source}/main.cpp" "int main() { return 0; }\n")
    file(WRITE "${source}/child/CMakeLists.txt" [=[
install(FILES ../main.cpp DESTINATION child COMPONENT probe)
]=])
    file(WRITE "${source}/CMakeLists.txt"
        "cmake_minimum_required(VERSION 3.24)\nproject(sanitizer_probe LANGUAGES CXX)\n"
        "include(\"${MODULE_DIR}/LoricaSanitizers.cmake\")\n"
        "add_executable(app main.cpp)\n"
        "install(FILES main.cpp DESTINATION root COMPONENT probe)\n"
        "add_subdirectory(child)\n${declaration}\n")
    expect_result("${name}" "${diagnostic}" "${CMAKE_COMMAND}" -S "${source}"
        -B "${WORK_DIR}/${name}/out" ${generator_args} ${ARGN})
endfunction()

set(generator_args -G "${GENERATOR}" "-DCMAKE_CXX_COMPILER=${CXX}"
    "-DCMAKE_BUILD_TYPE=Release" "-DCMAKE_CONFIGURATION_TYPES=Release")
if(PLATFORM)
    list(APPEND generator_args -A "${PLATFORM}")
endif()
if(TOOLSET)
    list(APPEND generator_args -T "${TOOLSET}")
endif()
string(RANDOM LENGTH 12 ALPHABET 0123456789abcdef unique)
set(WORK_DIR "${WORK_DIR}/${unique}")

configure(off [=[
foreach(property IN ITEMS SOURCES COMPILE_OPTIONS LINK_OPTIONS BUILD_RPATH INSTALL_RPATH
                          COMPILE_DEFINITIONS LORICA_SANITIZER_MODE)
    get_property(before_${property} TARGET app PROPERTY "${property}")
endforeach()
lorica_enable_sanitizers(app MODE off)
foreach(property IN ITEMS SOURCES COMPILE_OPTIONS LINK_OPTIONS BUILD_RPATH INSTALL_RPATH
                          COMPILE_DEFINITIONS LORICA_SANITIZER_MODE)
    get_property(after TARGET app PROPERTY "${property}")
    if(NOT "${after}" STREQUAL "${before_${property}}")
        message(FATAL_ERROR "off changed ${property}")
    endif()
endforeach()
if(DEFINED CACHE{CMAKE_SKIP_INSTALL_RULES} OR EXISTS "${CMAKE_BINARY_DIR}/CMakeFiles/lorica-sanitizers")
    message(FATAL_ERROR "off changed install rules or generated sanitizer sources")
endif()
]=] "")
expect_result(off_install "" "${CMAKE_COMMAND}" --install "${WORK_DIR}/off/out"
    --config Release --prefix "${WORK_DIR}/off/prefix")
configure(bad_mode "lorica_enable_sanitizers(app MODE debug)" "MODE must be")
configure(unsupported_abi "set(CMAKE_SIZEOF_VOID_P 4)\nlorica_enable_sanitizers(app MODE asan)" "supported 64-bit")
configure(inject_removed [=[
set_property(GLOBAL PROPERTY LORICA_REQUESTED_SANITIZER "")
]=] "requested injection mode was removed"
    "-DCMAKE_PROJECT_TOP_LEVEL_INCLUDES=${MODULE_DIR}/LoricaInject.cmake"
    -DLORICA_TARGETS=app -DLORICA_SANITIZER=asan)
if(WINDOWS)
    foreach(mode IN ITEMS tsan asan-ubsan)
        configure("${mode}" "lorica_enable_sanitizers(app MODE ${mode})" "Windows supports only MODE asan")
    endforeach()
    configure(arm64 "set(CMAKE_CXX_COMPILER_ARCHITECTURE_ID ARM64)\nlorica_enable_sanitizers(app MODE asan)"
        "requires native MSVC x64")
    configure(clang_cl "set(CMAKE_CXX_COMPILER_ID Clang)\nlorica_enable_sanitizers(app MODE asan)"
        "requires native MSVC x64")
elseif(LINUX)
    configure(unsupported_compiler "set(CMAKE_CXX_COMPILER_ID IntelLLVM)\nlorica_enable_sanitizers(app MODE asan)"
        "requires GCC or Clang")
endif()
if(LINUX AND REQUIRE_ACTIVE)
    configure(undeclared_mode [=[
add_library(bridge STATIC main.cpp)
target_link_libraries(app PRIVATE bridge)
lorica_enable_sanitizers(app MODE asan)
]=] "incompatible sanitizer modes in: bridge")
    configure(reverse_object [=[
add_library(objects OBJECT main.cpp)
target_sources(app PRIVATE "$<$<CONFIG:Release>:$<TARGET_OBJECTS:objects>>")
lorica_enable_sanitizers(objects MODE asan)
]=] "incompatible sanitizer modes in: objects")
    configure(late_memguard [=[
lorica_enable_sanitizers(app MODE asan)
function(mark_memguard)
    set_property(TARGET app PROPERTY LORICA_MEMGUARD_ACTIVE_MODE canary)
endfunction()
cmake_language(DEFER CALL mark_memguard)
]=] "incompatible with Lorica::memguard")
    configure(memguard_link [=[
add_library(Lorica::memguard SHARED IMPORTED)
set_property(TARGET Lorica::memguard PROPERTY IMPORTED_LOCATION /tmp/liblorica_memguard.so)
add_library(bridge INTERFACE)
target_link_libraries(bridge INTERFACE "$<LINK_ONLY:Lorica::memguard>")
target_link_libraries(app PRIVATE bridge)
lorica_enable_sanitizers(app MODE asan)
]=] "incompatible with Lorica::memguard")
    configure(mixed_flags [=[
lorica_enable_sanitizers(app MODE asan)
target_compile_options(app PRIVATE -fsanitize=thread)
]=] "conflicting sanitizer flag")
endif()

# The baseline Windows runners may lack MSVC ASan. The dedicated job sets
# REQUIRE_ACTIVE so that a missing runtime fails that job.
if(REQUIRE_ACTIVE)
    configure(conflict [=[
lorica_enable_sanitizers(app MODE asan)
lorica_enable_sanitizers(app MODE tsan)
]=] "conflicting modes")
    if(WINDOWS)
        configure(static_crt [=[
set_property(TARGET app PROPERTY MSVC_RUNTIME_LIBRARY MultiThreaded)
lorica_enable_sanitizers(app MODE asan)
]=] "requires the release shared CRT")
        configure(rtc [=[
target_compile_options(app PRIVATE /RTC1)
lorica_enable_sanitizers(app MODE asan)
]=] "")
        configure(edit_continue [=[
set_property(TARGET app PROPERTY MSVC_DEBUG_INFORMATION_FORMAT EditAndContinue)
lorica_enable_sanitizers(app MODE asan)
]=] "cannot use EditAndContinue")
    endif()
    set(refusal "Lorica: refusing to install a sanitizer-instrumented build")
    foreach(original IN ITEMS absent FALSE TRUE)
        set(cache_arg)
        if(NOT original STREQUAL "absent")
            set(cache_arg "-DCMAKE_SKIP_INSTALL_RULES:BOOL=${original}")
        endif()
        set(name "install_${original}")
        configure("${name}" [=[
lorica_enable_sanitizers(app MODE "${MODE}")
]=] "" -DMODE=asan ${cache_arg})
        set(build "${WORK_DIR}/${name}/out")
        set(prefix "${WORK_DIR}/${name}/prefix")
        expect_result(root "${refusal}" "${CMAKE_COMMAND}" --install "${build}" --config Release --prefix "${prefix}")
        expect_result(component "${refusal}" "${CMAKE_COMMAND}" --install "${build}" --config Release
            --component probe --prefix "${prefix}")
        expect_result(child "${refusal}" "${CMAKE_COMMAND}" --install "${build}/child" --config Release --prefix "${prefix}")
        if(EXISTS "${prefix}")
            message(FATAL_ERROR "a refused install created ${prefix}")
        endif()
        if(original STREQUAL "FALSE")
            set(transition -DMODE=asan -DLORICA_ALLOW_SANITIZER_INSTALL=ON)
        else()
            set(transition -DMODE=off)
        endif()
        expect_result(restore "" "${CMAKE_COMMAND}" -S "${WORK_DIR}/${name}/src" -B "${build}" ${transition})
        file(STRINGS "${build}/CMakeCache.txt" restored REGEX "^CMAKE_SKIP_INSTALL_RULES:")
        if(original STREQUAL "absent" AND restored OR
           NOT original STREQUAL "absent" AND NOT restored STREQUAL "CMAKE_SKIP_INSTALL_RULES:BOOL=${original}")
            message(FATAL_ERROR "skip-install cache was not restored to ${original}: ${restored}")
        endif()
        if(NOT original STREQUAL "TRUE")
            expect_result(restored_install "" "${CMAKE_COMMAND}" --install "${build}" --config Release
                --component probe --prefix "${prefix}")
            if(NOT EXISTS "${prefix}/root/main.cpp" OR NOT EXISTS "${prefix}/child/main.cpp")
                message(FATAL_ERROR "restored install omitted the root or child file")
            endif()
        endif()
    endforeach()
endif()
