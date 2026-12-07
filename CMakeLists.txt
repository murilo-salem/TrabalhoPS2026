cmake_minimum_required(VERSION 3.16)
project(sicxe_simulator LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

# Also works when the build directory is nested or outside the repository.
file(COPY web DESTINATION "${CMAKE_CURRENT_BINARY_DIR}")

# Núcleo independente de HTTP, compartilhado pelo servidor e pelos testes.
add_library(sicxe src/sicxe.cpp src/assembler.cpp src/macro_processor.cpp src/linker.cpp)
target_include_directories(sicxe PUBLIC src)
target_compile_options(sicxe PRIVATE -Wall -Wextra -Wpedantic)

add_executable(sicxe_sim src/main.cpp)
target_link_libraries(sicxe_sim PRIVATE sicxe)
target_compile_options(sicxe_sim PRIVATE -Wall -Wextra -Wpedantic)

enable_testing()
add_executable(sicxe_tests tests/test_sicxe.cpp)
target_link_libraries(sicxe_tests PRIVATE sicxe)
add_test(NAME sicxe_tests COMMAND sicxe_tests)

add_executable(sicxe_requirements_tests tests/test_requirements.cpp)
target_link_libraries(sicxe_requirements_tests PRIVATE sicxe)
target_compile_options(sicxe_requirements_tests PRIVATE -Wall -Wextra -Wpedantic)
add_test(NAME sicxe_requirements_tests COMMAND sicxe_requirements_tests)

add_executable(assembler_tests tests/test_assembler.cpp)
target_link_libraries(assembler_tests PRIVATE sicxe)
target_compile_options(assembler_tests PRIVATE -Wall -Wextra -Wpedantic)
add_test(NAME assembler_tests COMMAND assembler_tests)

add_executable(macro_processor_tests tests/test_macro_processor.cpp)
target_link_libraries(macro_processor_tests PRIVATE sicxe)
target_compile_options(macro_processor_tests PRIVATE -Wall -Wextra -Wpedantic)
add_test(NAME macro_processor_tests COMMAND macro_processor_tests)

add_executable(linker_tests tests/test_linker.cpp)
target_link_libraries(linker_tests PRIVATE sicxe)
target_compile_options(linker_tests PRIVATE -Wall -Wextra -Wpedantic)
add_test(NAME linker_tests COMMAND linker_tests)

# A suíte HTTP é opcional quando Python não está instalado; os testes do núcleo
# C++ continuam disponíveis sem essa dependência.
find_package(Python3 COMPONENTS Interpreter QUIET)
if(Python3_Interpreter_FOUND)
    add_test(NAME sicxe_http_tests
        COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/tests/test_http.py" "$<TARGET_FILE:sicxe_sim>")
endif()

# O pacote coloca web/ e os exemplos ao lado de bin/, como esperado por main.cpp.
install(TARGETS sicxe_sim RUNTIME DESTINATION bin)
install(DIRECTORY web examples docs DESTINATION .)
install(FILES README.md DESTINATION .)
set(CPACK_GENERATOR TGZ)
set(CPACK_PACKAGE_VERSION "1.0.0")
include(CPack)
