include_guard(GLOBAL)

function(_lorica_memguard_reject_flags location)
    foreach(flags IN LISTS ARGN)
        if(flags MATCHES "(^|[ ,;:])--?static(-pie)?($|[ ,;>])"
           OR flags MATCHES "-fsanitize=[^ >]*([,=])(address|thread|leak|memory|hwaddress)($|[, >])"
           OR flags MATCHES "-fsanitize=(address|thread|leak|memory|hwaddress)($|[, >])")
            message(FATAL_ERROR "Lorica memguard: incompatible sanitizer or static link flags in ${location}: ${flags}")
        endif()
    endforeach()
endfunction()

function(_lorica_memguard_check_target target)
    set(pending "${target}")
    set(seen)
    while(pending)
        list(POP_FRONT pending entry)
        if(NOT TARGET "${entry}" OR entry IN_LIST seen)
            continue()
        endif()
        list(APPEND seen "${entry}")
        foreach(property IN ITEMS COMPILE_OPTIONS LINK_OPTIONS LINK_FLAGS LINK_LIBRARIES INTERFACE_COMPILE_OPTIONS
                                  INTERFACE_LINK_OPTIONS INTERFACE_LINK_LIBRARIES)
            get_property(value TARGET "${entry}" PROPERTY "${property}")
            _lorica_memguard_reject_flags("${entry} ${property}" "${value}")
            if(property MATCHES "LINK_LIBRARIES$")
                foreach(dep IN LISTS value)
                    # Generator-expression usage requirements are also checked by the
                    # compiled selector and the runtime's weak-symbol check.
                    if(TARGET "${dep}")
                        list(APPEND pending "${dep}")
                    endif()
                endforeach()
            endif()
        endforeach()
    endwhile()

    get_property(dir TARGET "${target}" PROPERTY SOURCE_DIR)
    foreach(flags IN ITEMS CMAKE_C_FLAGS CMAKE_CXX_FLAGS CMAKE_EXE_LINKER_FLAGS)
        get_directory_property(value DIRECTORY "${dir}" DEFINITION "${flags}")
        _lorica_memguard_reject_flags("${flags}" "${value}")
        get_directory_property(configs DIRECTORY "${dir}" DEFINITION CMAKE_CONFIGURATION_TYPES)
        get_directory_property(build_type DIRECTORY "${dir}" DEFINITION CMAKE_BUILD_TYPE)
        foreach(config IN LISTS configs build_type)
            string(TOUPPER "${config}" config)
            get_directory_property(value DIRECTORY "${dir}" DEFINITION "${flags}_${config}")
            _lorica_memguard_reject_flags("${flags}_${config}" "${value}")
            get_property(value TARGET "${target}" PROPERTY "LINK_FLAGS_${config}")
            _lorica_memguard_reject_flags("${target} LINK_FLAGS_${config}" "${value}")
        endforeach()
    endforeach()
endfunction()

function(_lorica_memguard_check_all)
    get_property(targets GLOBAL PROPERTY LORICA_MEMGUARD_CHECK_TARGETS)
    foreach(target IN LISTS targets)
        _lorica_memguard_check_target("${target}")
    endforeach()
endfunction()

function(lorica_enable_memguard target)
    cmake_parse_arguments(PARSE_ARGV 1 mg "" "MODE" "")
    if(mg_UNPARSED_ARGUMENTS OR mg_KEYWORDS_MISSING_VALUES OR NOT DEFINED mg_MODE
       OR NOT mg_MODE MATCHES "^(off|canary|guard-page|sampled)$")
        message(FATAL_ERROR "Lorica memguard: MODE must be off, canary, guard-page or sampled")
    endif()
    if(NOT TARGET "${target}")
        message(FATAL_ERROR "Lorica memguard: unknown target '${target}'")
    endif()
    get_property(previous TARGET "${target}" PROPERTY LORICA_MEMGUARD_ACTIVE_MODE)
    if(previous)
        if(NOT previous STREQUAL mg_MODE)
            message(FATAL_ERROR "Lorica memguard: conflicting modes for '${target}'")
        endif()
        return()
    endif()
    if(mg_MODE STREQUAL "off")
        return()
    endif()
    if(NOT CMAKE_SYSTEM_NAME STREQUAL "Linux")
        message(FATAL_ERROR "Lorica memguard: non-off modes require Linux with glibc")
    endif()
    get_property(kind TARGET "${target}" PROPERTY TYPE)
    get_property(imported TARGET "${target}" PROPERTY IMPORTED)
    get_property(alias TARGET "${target}" PROPERTY ALIASED_TARGET)
    if(NOT kind STREQUAL "EXECUTABLE" OR imported OR alias)
        message(FATAL_ERROR "Lorica memguard: '${target}' must be a locally built EXECUTABLE")
    endif()
    if(NOT TARGET Lorica::memguard)
        message(FATAL_ERROR "Lorica memguard: build or install the memguard component first")
    endif()
    get_property(languages GLOBAL PROPERTY ENABLED_LANGUAGES)
    foreach(lang IN ITEMS C CXX)
        if(lang IN_LIST languages AND NOT CMAKE_${lang}_COMPILER_ID MATCHES "^(GNU|Clang)$")
            message(FATAL_ERROR "Lorica memguard: unsupported ${lang} compiler")
        endif()
    endforeach()
    _lorica_memguard_check_target("${target}")
    get_property(scheduled GLOBAL PROPERTY LORICA_MEMGUARD_CHECK_TARGETS)
    if(NOT scheduled)
        cmake_language(DEFER DIRECTORY "${CMAKE_SOURCE_DIR}" CALL _lorica_memguard_check_all)
    endif()
    set_property(GLOBAL APPEND PROPERTY LORICA_MEMGUARD_CHECK_TARGETS "${target}")
    set_property(TARGET "${target}" PROPERTY LORICA_MEMGUARD_ACTIVE_MODE "${mg_MODE}")

    set(modes off canary guard-page sampled)
    list(FIND modes "${mg_MODE}" mode_number)
    string(MAKE_C_IDENTIFIER "${target}" selector_id)
    string(SHA256 selector_hash "${target}")
    set(selector "${CMAKE_CURRENT_BINARY_DIR}/lorica-memguard/${selector_id}-${selector_hash}.c")
    file(CONFIGURE OUTPUT "${selector}" CONTENT [=[
#include <features.h>
#ifndef __GLIBC__
#error "Lorica memguard requires glibc"
#endif
#ifndef __has_feature
#define __has_feature(feature) 0
#endif
#if defined(__SANITIZE_ADDRESS__) || defined(__SANITIZE_THREAD__) || \
    __has_feature(address_sanitizer) || __has_feature(thread_sanitizer) || \
    __has_feature(leak_sanitizer) || __has_feature(memory_sanitizer) || \
    __has_feature(hwaddress_sanitizer)
#error "Lorica memguard: incompatible sanitizer"
#endif
#ifdef __cplusplus
extern "C" {
__attribute__((visibility("default"))) extern const int lorica_memguard_link_mode = @mode_number@;
}
#else
__attribute__((visibility("default"))) const int lorica_memguard_link_mode = @mode_number@;
#endif
]=] @ONLY)
    # A CXX-only consumer must not need to enable another language.
    if(NOT "C" IN_LIST languages)
        set_source_files_properties("${selector}" TARGET_DIRECTORY "${target}" PROPERTIES LANGUAGE CXX)
    endif()
    target_sources("${target}" PRIVATE "${selector}")
    target_compile_options("${target}" PRIVATE -fno-builtin-malloc -fno-builtin-calloc
        -fno-builtin-realloc -fno-builtin-free)
    target_link_options("${target}" BEFORE PRIVATE
        "SHELL:-Wl,--no-as-needed \"$<TARGET_FILE:Lorica::memguard>\" -Wl,--as-needed"
        "LINKER:--export-dynamic-symbol=lorica_memguard_link_mode")
    add_dependencies("${target}" Lorica::memguard)
    set_property(TARGET "${target}" APPEND PROPERTY BUILD_RPATH "$<TARGET_FILE_DIR:Lorica::memguard>")
    get_property(installed TARGET Lorica::memguard PROPERTY IMPORTED)
    if(installed)
        set(install_rpath "$<TARGET_FILE_DIR:Lorica::memguard>")
    else()
        get_property(lib_relative TARGET Lorica::memguard PROPERTY LORICA_MEMGUARD_INSTALL_LIB)
        set(install_rpath "$ORIGIN/${lib_relative}")
    endif()
    set_property(TARGET "${target}" APPEND PROPERTY INSTALL_RPATH "${install_rpath}")
endfunction()
