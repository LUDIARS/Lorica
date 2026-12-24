cmake_minimum_required(VERSION 3.24)
# SPEC-LR-CONTRACTS (LR-CONTRACT-12): the contract tests that need no Lorica
# hardening, for the platforms outside the hardening support (Apple platforms,
# Android). Built as part of Lorica with LORICA_BUILD_PORTABLE_TESTS, or standalone
# against an installed Lorica. The sources are the ones the full suite builds; no
# target here calls lorica_harden_target.
if(CMAKE_SOURCE_DIR STREQUAL CMAKE_CURRENT_SOURCE_DIR)
    project(LoricaPortableContractTests LANGUAGES CXX)
    find_package(Lorica 0.1 CONFIG REQUIRED COMPONENTS contracts)
    enable_testing()
endif()

# A cross-compiled test cannot run on the build host: it is built, not registered.
set(lorica_portable_run TRUE)
if(CMAKE_CROSSCOMPILING)
    set(lorica_portable_run FALSE)
else()
    find_package(Python3 REQUIRED COMPONENTS Interpreter)
endif()
set(lorica_portable_sources "${CMAKE_CURRENT_SOURCE_DIR}/..")

function(lorica_portable_add_test name target)
    if(NOT lorica_portable_run)
        return()
    endif()
    add_test(NAME ${name} COMMAND ${ARGN})
    if(WIN32)
        set_tests_properties(${name} PROPERTIES ENVIRONMENT_MODIFICATION
            "PATH=path_list_prepend:$<TARGET_FILE_DIR:Lorica::contracts>")
    endif()
endfunction()

# The in-body macros and the overlay under observe, at each supported standard.
foreach(standard IN ITEMS 17 20 23)
    if("cxx_std_${standard}" IN_LIST CMAKE_CXX_COMPILE_FEATURES)
        foreach(suite IN ITEMS observe overlay)
            set(target lorica_portable_contracts_${suite}_cxx${standard})
            add_executable(${target} "${lorica_portable_sources}/contracts_${suite}.cpp")
            target_link_libraries(${target} PRIVATE Lorica::contracts)
            target_compile_definitions(${target} PRIVATE LORICA_CONTRACT_EVALUATION_SEMANTIC=observe)
            set_target_properties(${target} PROPERTIES
                CXX_STANDARD ${standard} CXX_STANDARD_REQUIRED ON CXX_EXTENSIONS OFF)
            lorica_portable_add_test(lorica.portable.contracts.${suite}.cxx${standard} ${target} ${target})
        endforeach()
    endif()
endforeach()

# Headers only: an ignored contract must not need the runtime library.
add_executable(lorica_portable_contracts_ignore "${lorica_portable_sources}/contracts_ignore.cpp")
target_link_libraries(lorica_portable_contracts_ignore PRIVATE Lorica::boundary)
target_compile_definitions(lorica_portable_contracts_ignore PRIVATE LORICA_CONTRACT_EVALUATION_SEMANTIC=ignore)
target_compile_features(lorica_portable_contracts_ignore PRIVATE cxx_std_17)
lorica_portable_add_test(lorica.portable.contracts.ignore lorica_portable_contracts_ignore
    lorica_portable_contracts_ignore)

# Termination in children, as in-body macros and as an overlay.
set(lorica_portable_variants enforce quick_enforce)
if(NOT MSVC)
    list(APPEND lorica_portable_variants enforce_noexceptions)
endif()
foreach(variant IN LISTS lorica_portable_variants)
    string(REPLACE "_noexceptions" "" semantic "${variant}")
    set(harness_exceptions exceptions)
    if(variant MATCHES "_noexceptions$")
        set(harness_exceptions)
    endif()
    foreach(form IN ITEMS "" overlay_)
        set(target lorica_portable_contracts_${form}${variant})
        add_executable(${target} "${lorica_portable_sources}/contracts_termination.cpp")
        target_link_libraries(${target} PRIVATE Lorica::contracts)
        target_compile_definitions(${target} PRIVATE
            LORICA_CONTRACT_EVALUATION_SEMANTIC=${semantic}
            $<$<BOOL:${form}>:LORICA_TEST_OVERLAY>)
        target_compile_features(${target} PRIVATE cxx_std_17)
        if(variant MATCHES "_noexceptions$")
            target_compile_options(${target} PRIVATE -fno-exceptions)
        endif()
        string(REPLACE "_" "" harness_form "${form}")
        lorica_portable_add_test(lorica.portable.contracts.${form}${variant} ${target}
            ${Python3_EXECUTABLE} "${lorica_portable_sources}/contract_termination.py"
            $<TARGET_FILE:${target}> ${semantic} ${harness_form} ${harness_exceptions})
    endforeach()
endforeach()
