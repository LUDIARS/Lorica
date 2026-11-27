if(NOT TARGET Lorica::memguard)
    return()
endif()

find_package(Threads REQUIRED)
foreach(mode IN ITEMS off canary guard-page sampled)
    add_executable(lorica_memguard_${mode} probe.c)
    set_target_properties(lorica_memguard_${mode} PROPERTIES C_STANDARD 11 C_STANDARD_REQUIRED YES C_EXTENSIONS NO)
    target_compile_definitions(lorica_memguard_${mode} PRIVATE _GNU_SOURCE)
    target_link_libraries(lorica_memguard_${mode} PRIVATE Threads::Threads)
    lorica_enable_memguard(lorica_memguard_${mode} MODE "${mode}")
    add_test(NAME lorica.memguard.${mode} COMMAND "${Python3_EXECUTABLE}"
        "${CMAKE_CURRENT_SOURCE_DIR}/check.py" "$<TARGET_FILE:lorica_memguard_${mode}>" "${mode}")
endforeach()

add_executable(lorica_memguard_bootstrap bootstrap.c
    "${PROJECT_SOURCE_DIR}/src/memguard/bootstrap.c" "${PROJECT_SOURCE_DIR}/src/memguard/diagnostic.c")
target_include_directories(lorica_memguard_bootstrap PRIVATE "${PROJECT_SOURCE_DIR}/include"
    "${PROJECT_SOURCE_DIR}/src/memguard")
set_target_properties(lorica_memguard_bootstrap PROPERTIES C_STANDARD 11 C_STANDARD_REQUIRED YES C_EXTENSIONS NO)
add_test(NAME lorica.memguard.bootstrap COMMAND lorica_memguard_bootstrap)
