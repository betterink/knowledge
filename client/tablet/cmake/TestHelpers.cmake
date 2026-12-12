cmake_minimum_required(VERSION 3.21)
get_filename_component(root "${CMAKE_CURRENT_LIST_DIR}/.." ABSOLUTE)
file(GLOB_RECURSE sources RELATIVE "${root}" "${root}/*.cpp" "${root}/*.h")
list(FILTER sources INCLUDE REGEX "(^|/)tests/")
list(REMOVE_ITEM sources
    toolkit/markdown/tests/blocks_test.cpp
    toolkit/markdown/tests/inline_text_test.cpp
    toolkit/markdown/tests/parser_test.cpp
    toolkit/markdown/tests/vault_test.cpp)

set(prefix "\n[ \t]*((static|inline|constexpr|const|volatile|unsigned|signed|long)[ \t]+)*")
set(function "(bool|void|int|auto)[ \t]+(waitUntil|check)[ \t]*\\([^;{]*([{]|$)")
set(counter "(int|short|long|unsigned|auto|size_t|std::size_t)[ \t]+failures[ \t]*[=;{(,]")
foreach(source IN LISTS sources)
    file(READ "${root}/${source}" contents)
    set(contents "\n${contents}")
    if(contents MATCHES "${prefix}(${function}|${counter})")
        string(FIND "${contents}" "${CMAKE_MATCH_0}" offset)
        string(SUBSTRING "${contents}" 0 ${offset} preceding)
        string(REGEX REPLACE "[^\n]+" "" newlines "${preceding}")
        string(LENGTH "${newlines}" line)
        math(EXPR line "${line} + 1")
        message(FATAL_ERROR "${source}:${line}: use TestSupport.h from rm::testing")
    endif()
endforeach()
