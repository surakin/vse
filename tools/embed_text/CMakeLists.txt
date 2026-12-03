# embed_text: puts a text file into a C++ source (the script demo's demo_script.cpp under vsebuild; CMake does it with configure_file).
# Runs during the build and is never linked into the engine.
add_executable(embed_text main.cpp)
target_compile_options(embed_text PRIVATE ${ENGINE_PRODUCTION_COMPILE_OPTIONS})
target_link_libraries(embed_text PRIVATE foundation)
