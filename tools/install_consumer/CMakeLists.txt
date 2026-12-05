# The install test: installs the engine to a scratch prefix and builds a small C host against the installed package alone, through
# engine.pc and the compiler or through find_package(Engine). A C++ program since Phase 29 Day 531 (it was
# tests/engine_library/install_consumer.cmake).
add_executable(install_consumer main.cpp)
target_compile_options(install_consumer PRIVATE ${ENGINE_PRODUCTION_COMPILE_OPTIONS})
target_link_libraries(install_consumer PRIVATE gate_support)
