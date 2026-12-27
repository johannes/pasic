# 3.28: C++20 named modules (with the Ninja generator and clang-scan-deps).
cmake_minimum_required(VERSION 3.28)
project(PASIC LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

if(CMAKE_CXX_COMPILER_ID MATCHES "Clang|GNU")
    add_compile_options(-Wall -Wextra -Wpedantic)
endif()

# Standard library: libc++, used through `import std;` (DESIGN.md section
# 21.1). Its std module is built here from the sources libc++ installs, found
# through libc++.modules.json. That file's paths are relative to the
# compiler's lib directory, but distributions install it elsewhere and link it
# there (Debian), which also breaks CMake's experimental import-std support;
# so the source is looked up from each candidate directory.
if(NOT CMAKE_CXX_COMPILER_ID MATCHES "Clang")
    message(FATAL_ERROR "PASIC needs clang with libc++ (import std)")
endif()
add_compile_options(-stdlib=libc++)
add_link_options(-stdlib=libc++)
execute_process(COMMAND ${CMAKE_CXX_COMPILER} -stdlib=libc++ -print-file-name=libc++.modules.json
                OUTPUT_VARIABLE libcxx_json OUTPUT_STRIP_TRAILING_WHITESPACE)
if(NOT IS_ABSOLUTE "${libcxx_json}" OR NOT EXISTS "${libcxx_json}")
    message(FATAL_ERROR "libc++.modules.json not found: install libc++ with its module sources (libc++-dev)")
endif()
file(READ "${libcxx_json}" libcxx_json_text)
string(JSON std_source GET "${libcxx_json_text}" modules 0 source-path)
file(REAL_PATH "${CMAKE_CXX_COMPILER}" compiler_path)
get_filename_component(compiler_prefix "${compiler_path}" DIRECTORY)
file(REAL_PATH "${libcxx_json}" libcxx_json_real)
set(candidates "${libcxx_json}" "${libcxx_json_real}" "${compiler_prefix}/../lib/libc++.modules.json")
set(PASIC_STD_CPPM "")
foreach(candidate IN LISTS candidates)
    get_filename_component(dir "${candidate}" DIRECTORY)
    get_filename_component(source "${dir}/${std_source}" ABSOLUTE)
    if(EXISTS "${source}")
        set(PASIC_STD_CPPM "${source}")
        break()
    endif()
endforeach()
if(NOT PASIC_STD_CPPM)
    message(FATAL_ERROR "std.cppm (${std_source}) not found relative to ${candidates}")
endif()
get_filename_component(std_dir "${PASIC_STD_CPPM}" DIRECTORY)
message(STATUS "std module: ${PASIC_STD_CPPM}")

add_library(pasic_std STATIC)
target_sources(pasic_std PUBLIC FILE_SET CXX_MODULES BASE_DIRS "${std_dir}" FILES "${PASIC_STD_CPPM}")
target_compile_options(pasic_std PRIVATE -Wno-reserved-module-identifier -Wno-reserved-user-defined-literal)
set_target_properties(pasic_std PROPERTIES POSITION_INDEPENDENT_CODE ON)
link_libraries(pasic_std)

enable_testing()
add_subdirectory(src)
add_subdirectory(tests)
