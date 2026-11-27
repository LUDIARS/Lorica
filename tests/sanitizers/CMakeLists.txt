cmake_minimum_required(VERSION 3.24)
project(LoricaSanitizerConsumer LANGUAGES C CXX)

set(root "${CMAKE_CURRENT_SOURCE_DIR}/../..")
file(CONFIGURE OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/part.c" CONTENT [=[
int lorica_part(void) { return 17; }
]=])
file(CONFIGURE OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/object.cpp" CONTENT [=[
int lorica_object() { return 23; }
]=])
file(CONFIGURE OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/main.cpp" CONTENT [=[
#include <cstdlib>
extern "C" int lorica_part(void);
int lorica_object();
int main()
{
    auto* value = static_cast<int*>(std::malloc(sizeof(int)));
    if (value == nullptr) { return 1; }
    *value = lorica_part() + lorica_object();
    const int result = *value;
    std::free(value);
    return result == 40 ? 0 : 1;
}
]=])
add_library(part STATIC "${CMAKE_CURRENT_BINARY_DIR}/part.c")
add_library(objects OBJECT "${CMAKE_CURRENT_BINARY_DIR}/object.cpp")
add_executable(app "${CMAKE_CURRENT_BINARY_DIR}/main.cpp" $<TARGET_OBJECTS:objects>)
target_link_libraries(app PRIVATE part)

enable_testing()
find_package(Python3 REQUIRED COMPONENTS Interpreter)
add_test(NAME profile.smoke COMMAND app)
if(WIN32)
    get_filename_component(compiler_bin "${CMAKE_CXX_COMPILER}" DIRECTORY)
    set_tests_properties(profile.smoke PROPERTIES ENVIRONMENT_MODIFICATION
        "PATH=path_list_prepend:${compiler_bin}")
endif()
add_test(NAME profile.artifact COMMAND "${Python3_EXECUTABLE}" "${root}/tools/verify_binary.py"
    $<TARGET_FILE:app>)
set_tests_properties(profile.artifact PROPERTIES
    PASS_REGULAR_EXPRESSION "Lorica verification failed: sanitizer runtime")
add_test(NAME profile.refusals COMMAND "${CMAKE_COMMAND}"
    "-DMODULE_DIR=${root}/cmake" "-DWORK_DIR=${CMAKE_CURRENT_BINARY_DIR}/refusals"
    "-DGENERATOR=${CMAKE_GENERATOR}" "-DPLATFORM=${CMAKE_GENERATOR_PLATFORM}"
    "-DTOOLSET=${CMAKE_GENERATOR_TOOLSET}" "-DCXX=${CMAKE_CXX_COMPILER}"
    "-DWINDOWS=${WIN32}" "-DLINUX=$<STREQUAL:${CMAKE_SYSTEM_NAME},Linux>" -DREQUIRE_ACTIVE=ON
    -P "${root}/tests/sanitizer_refusals.cmake")
