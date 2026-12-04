# The backend list gates of the debugging facilities and the audio devices (BACKEND.md against the `Backend:` labels of the
# headers). A C++ program since Phase 29 Day 529 (they were check_backend_lists.cmake and check_audio_backend_lists.cmake).
add_executable(backend_lists_check main.cpp)
target_compile_options(backend_lists_check PRIVATE ${ENGINE_PRODUCTION_COMPILE_OPTIONS})
target_link_libraries(backend_lists_check PRIVATE gate_support)
