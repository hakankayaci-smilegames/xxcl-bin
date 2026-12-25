cmake_minimum_required(VERSION 3.13)
project(xbe-inspect VERSION 1.0.0 LANGUAGES CXX)

include(CTest)
find_package(Threads REQUIRED)

# Git state can change between builds without a CMake reconfigure.
add_custom_target(xxcl_version
    COMMAND "${CMAKE_COMMAND}" -DVERSION=${PROJECT_VERSION}
            -P "${CMAKE_CURRENT_SOURCE_DIR}/cmake/version.cmake"
    BYPRODUCTS xxcl_version.hpp
    VERBATIM)

# Share the i386 ABI and the actual device implementations with the tests.
# A guest caller only guarantees four-byte stack alignment.
add_library(xxcl_core STATIC
    src/xbe.cpp
    src/loader.cpp
    src/kernel.cpp
    src/kernel/apu.cpp
    src/kernel/apu_voice.cpp
    src/kernel/apu_dsp.cpp
    src/kernel/apu_dsp_dma.cpp
    src/kernel/critical_section.cpp
    src/kernel/device_io.cpp
    src/kernel/dispatcher.cpp
    src/kernel/ex.cpp
    src/kernel/exports.cpp
    src/kernel/guest_dma_memory.cpp
    src/kernel/hal.cpp
    src/kernel/handles.cpp
    src/kernel/io.cpp
    src/kernel/ke.cpp
    src/kernel/kpcr.cpp
    src/kernel/mm.cpp
    src/kernel/mmio.cpp
    src/kernel/nt_time.cpp
    src/kernel/ohci.cpp
    src/kernel/nv2a.cpp
    src/kernel/nv2a_blit.cpp
    src/kernel/nv2a_graphics.cpp
    src/kernel/nv2a_raster.cpp
    src/kernel/nv2a_texture.cpp
    src/kernel/physical_memory.cpp
    src/kernel/ps.cpp
    src/kernel/rtl.cpp
    src/kernel/unwind.cpp
    src/kernel/vfs.cpp
    src/kernel/virtual_memory.cpp
    src/kernel/xodk.cpp
    src/kernel/xodk_system.cpp
    src/kernel/xe.cpp
)
set_source_files_properties(src/kernel/nv2a_blit.cpp src/kernel/nv2a_raster.cpp
    PROPERTIES COMPILE_OPTIONS "-msse2")
target_compile_features(xxcl_core PUBLIC cxx_std_20)
target_compile_options(xxcl_core PUBLIC -m32 -mstackrealign -fno-omit-frame-pointer -Wall -Wextra)
target_compile_definitions(xxcl_core PUBLIC _FILE_OFFSET_BITS=64)
target_link_options(xxcl_core PUBLIC -m32)
# Link through the i386 compiler driver, even when CMake detects an amd64 host.
target_link_libraries(xxcl_core PUBLIC Threads::Threads crypto)

configure_file(launcher.py launcher.py COPYONLY)
configure_file(runtime_panel.py runtime_panel.py COPYONLY)
add_executable(xbe-inspect src/main.cpp src/audio/playback.cpp src/video/window.cpp src/video/gamepad.cpp src/video/keyboard.cpp)
target_link_libraries(xbe-inspect PRIVATE xxcl_core SDL2)
add_dependencies(xbe-inspect xxcl_version)
target_include_directories(xbe-inspect PRIVATE "${CMAKE_CURRENT_BINARY_DIR}")

if(BUILD_TESTING)
    add_executable(audio_playback_tests tests/audio_playback_tests.cpp src/audio/playback.cpp)
    target_link_libraries(audio_playback_tests PRIVATE xxcl_core SDL2)
    add_test(NAME audio_playback_tests COMMAND audio_playback_tests)
    add_executable(gamepad_tests tests/gamepad_tests.cpp src/video/window.cpp src/video/gamepad.cpp src/video/keyboard.cpp)
    target_link_libraries(gamepad_tests PRIVATE xxcl_core SDL2)
    add_test(NAME gamepad_tests COMMAND gamepad_tests)
    set_tests_properties(gamepad_tests PROPERTIES TIMEOUT 8 ENVIRONMENT "SDL_VIDEODRIVER=dummy")
    foreach(test IN ITEMS
        apu_contract_tests
        apu_voice_tests
        apu_dsp_contract_tests
        apu_dsp_dma_contract_tests
        xodk_tests
        io_contract_tests
        kernel_runtime_tests
        memory_contract_tests
        mmio_contract_tests
        ohci_contract_tests
        nv2a_contract_tests
        nv2a_dxt_tests
        nv2a_graphics_tests
        nv2a_scanline_tests
        physical_memory_contract_tests
        vfs_contract_tests
    )
        add_executable(${test} tests/${test}.cpp)
        target_link_libraries(${test} PRIVATE xxcl_core)
        add_test(NAME ${test} COMMAND ${test})
    endforeach()
    set_tests_properties(kernel_runtime_tests PROPERTIES TIMEOUT 8)

    find_program(GDB_PATH gdb)
    if(GDB_PATH)
        add_test(NAME debugger_commands COMMAND ${GDB_PATH} -nx -batch
            -x ${CMAKE_CURRENT_SOURCE_DIR}/xxcl.gdb
            -ex "help xxcl-threads" -ex "help xxcl-pc" $<TARGET_FILE:xbe-inspect>)
    endif()
    find_package(Python3 COMPONENTS Interpreter QUIET)
    if(Python3_Interpreter_FOUND)
        add_test(NAME first_frame
            COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/tests/first_frame.py
                    --verify $<TARGET_FILE:xbe-inspect>)
        add_test(NAME loader_contract
            COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/tests/loader_contract.py
                    $<TARGET_FILE:xbe-inspect>)
        set_tests_properties(first_frame loader_contract PROPERTIES TIMEOUT 12)
        execute_process(COMMAND ${Python3_EXECUTABLE} -c "import PyQt6.QtWidgets"
                        RESULT_VARIABLE qt_status ERROR_QUIET)
        if(qt_status EQUAL 0)
            add_test(NAME launcher_contract
                COMMAND ${Python3_EXECUTABLE} -B ${CMAKE_CURRENT_SOURCE_DIR}/tests/launcher_contract.py
                        $<TARGET_FILE:xbe-inspect>)
            set_tests_properties(launcher_contract PROPERTIES TIMEOUT 15)
        endif()
    endif()
endif()
