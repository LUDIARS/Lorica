option(LORICA_BUILD_MEMGUARD "Build the Linux detachable memory-guard hook (Lorica::memguard)" OFF)
if(NOT LORICA_BUILD_MEMGUARD)
    list(APPEND lorica_header_excludes PATTERN memguard.h EXCLUDE)
    return()
endif()
if(NOT CMAKE_SYSTEM_NAME STREQUAL "Linux")
    message(FATAL_ERROR "Lorica memguard: LORICA_BUILD_MEMGUARD requires Linux with glibc")
endif()
enable_language(C)
if(NOT CMAKE_C_COMPILER_ID MATCHES "^(GNU|Clang)$")
    message(FATAL_ERROR "Lorica memguard: a GNU or Clang C compiler is required")
endif()
include(CheckCSourceCompiles)
function(_lorica_memguard_check_libc)
    set(CMAKE_TRY_COMPILE_TARGET_TYPE STATIC_LIBRARY)
    check_c_source_compiles([=[
#include <features.h>
#ifndef __GLIBC__
#error "Lorica memguard requires glibc"
#endif
int main(void) { return 0; }
]=] LORICA_MEMGUARD_HAS_GLIBC)
    if(NOT LORICA_MEMGUARD_HAS_GLIBC)
        message(FATAL_ERROR "Lorica memguard: could not compile against glibc")
    endif()
endfunction()
_lorica_memguard_check_libc()
set(THREADS_PREFER_PTHREAD_FLAG TRUE)
find_package(Threads REQUIRED)
add_library(lorica_memguard SHARED
    src/memguard/bootstrap.c src/memguard/canary.c src/memguard/diagnostic.c
    src/memguard/hooks.c src/memguard/registry.c src/memguard/runtime.c src/memguard/slab.c)
add_library(Lorica::memguard ALIAS lorica_memguard)
set_target_properties(lorica_memguard PROPERTIES EXPORT_NAME memguard C_STANDARD 11
    C_STANDARD_REQUIRED YES C_EXTENSIONS NO C_VISIBILITY_PRESET hidden SOVERSION ${PROJECT_VERSION_MAJOR})
file(RELATIVE_PATH lorica_memguard_install_lib "${CMAKE_INSTALL_FULL_BINDIR}" "${CMAKE_INSTALL_FULL_LIBDIR}")
set_property(TARGET lorica_memguard PROPERTY LORICA_MEMGUARD_INSTALL_LIB "${lorica_memguard_install_lib}")
target_compile_definitions(lorica_memguard PRIVATE _GNU_SOURCE)
target_compile_options(lorica_memguard PRIVATE
    -fno-builtin-malloc -fno-builtin-calloc -fno-builtin-realloc -fno-builtin-free)
target_include_directories(lorica_memguard PUBLIC
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
    $<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>)
target_link_libraries(lorica_memguard PRIVATE Threads::Threads ${CMAKE_DL_LIBS})
target_link_options(lorica_memguard PRIVATE LINKER:-z,nodlopen LINKER:-z,now)
install(TARGETS lorica_memguard EXPORT LoricaTargets LIBRARY DESTINATION ${CMAKE_INSTALL_LIBDIR})
