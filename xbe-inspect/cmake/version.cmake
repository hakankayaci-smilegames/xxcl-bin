cmake_minimum_required(VERSION 3.13)

# Source archives use the release version even inside another Git checkout.
get_filename_component(root "${CMAKE_CURRENT_LIST_DIR}/.." ABSOLUTE)
if(EXISTS "${root}/../.git")
    execute_process(COMMAND git rev-parse --short=10 HEAD WORKING_DIRECTORY "${root}"
        OUTPUT_VARIABLE revision OUTPUT_STRIP_TRAILING_WHITESPACE ERROR_QUIET)
endif()

if(revision MATCHES "^[0-9a-f]+$")
    string(APPEND VERSION "+g${revision}")
    execute_process(COMMAND git --no-optional-locks status --porcelain --untracked-files=all --
        ":(glob)src/**/*.cpp" ":(glob)src/**/*.hpp" launcher.py runtime_panel.py CMakeLists.txt ":(glob)cmake/*.cmake"
        WORKING_DIRECTORY "${root}" OUTPUT_VARIABLE changes ERROR_QUIET)
    if(NOT changes STREQUAL "")
        # Only fingerprint build inputs. Use paths relative to xbe-inspect so
        # the same edits in different checkouts give the same version.
        file(GLOB_RECURSE sources RELATIVE "${root}" "${root}/src/*.cpp" "${root}/src/*.hpp")
        file(GLOB config LIST_DIRECTORIES false RELATIVE "${root}"
            "${root}/launcher.py" "${root}/runtime_panel.py" "${root}/CMakeLists.txt" "${root}/cmake/*.cmake")
        list(APPEND sources ${config})
        list(SORT sources)
        foreach(path IN LISTS sources)
            if(NOT IS_SYMLINK "${root}/${path}")
                file(SHA256 "${root}/${path}" digest)
                string(APPEND inputs "${path}:${digest}\n")
            endif()
        endforeach()
        string(SHA256 fingerprint "${inputs}")
        string(SUBSTRING "${fingerprint}" 0 8 short)
        string(APPEND VERSION ".dev.${short}")
    endif()
endif()

# Preserve the header timestamp on incremental builds.
set(header "#pragma once\ninline constexpr char xxcl_version[] = \"${VERSION}\";\n")
if(EXISTS xxcl_version.hpp)
    file(READ xxcl_version.hpp previous)
endif()
if(NOT header STREQUAL previous)
    file(WRITE xxcl_version.hpp "${header}")
endif()
