# Command-line checks of the settings options every demo has (--list-settings, --help, --set, --save-settings, the environment, the old flags).
# They need no GPU: each program exits before it opens a window or a device. See tools/demo_checks.
function(demo_settings_tests demo)
  set(check $<TARGET_FILE:demo_checks> --mode settings_cli --exe $<TARGET_FILE:${demo}>)
  set(golden ${CMAKE_SOURCE_DIR}/game/${demo})
  set(work ${ENGINE_TEST_TMP_DIR}/cli/${demo})
  add_test(NAME ${demo}_settings_list COMMAND ${check} --work ${work}_list --kind golden --arg --list-settings --golden ${golden}/listsettings.golden)
  add_test(NAME ${demo}_settings_help COMMAND ${check} --work ${work}_help --kind golden --arg --help --golden ${golden}/help.golden)
  add_test(NAME ${demo}_settings_set_every_type COMMAND ${check} --work ${work}_set_every_type --kind regex
    --arg --set --arg log.logrhi.verbosity=debug --arg --set --arg renderer.fullscreen=true --arg --set --arg renderer.present_mode=mailbox
    --arg --set --arg renderer.render_scale=0.5 --arg --set --arg "renderer.adapter=\"two words\"" --arg --set --arg renderer.width=96 --arg --list-settings
    --expect "log.logrhi.verbosity +debug .*from command line \\(--set log.logrhi.verbosity=debug\\).*renderer.adapter +\"two words\" .*renderer.fullscreen +true .*renderer.present_mode +mailbox .*renderer.render_scale +0.5 .*renderer.width +96 .*from command line \\(--set renderer.width=96\\)"
    --expect-code 0)
  add_test(NAME ${demo}_settings_environment COMMAND ${check} --work ${work}_environment --kind regex --env ENGINE_RHI_GPU=llvmpipe --env ENGINE_SETTING_RENDERER__WIDTH=800 --arg --list-settings
    --expect "renderer.adapter +\"llvmpipe\" .*from environment \\(\\$ENGINE_RHI_GPU\\).*renderer.width +800 .*from environment \\(\\$ENGINE_SETTING_RENDERER__WIDTH\\)" --expect-code 0)
  add_test(NAME ${demo}_settings_old_flags COMMAND ${check} --work ${work}_old_flags --kind regex --arg --no-vsync --arg --validation --arg --gpu --arg abc --arg --backend --arg x11 --arg --list-settings
    --expect "platform.window_backend +x11 .*renderer.adapter +\"abc\" .*renderer.present_mode +immediate .*renderer.sync_validation +true .*renderer.validation +on " --expect-code 0)
  add_test(NAME ${demo}_settings_legacy_flag_yields COMMAND ${check} --work ${work}_legacy_flag_yields --kind regex --arg --no-vsync --arg --set --arg renderer.present_mode=fifo --arg --list-settings
    --expect "renderer.present_mode +fifo .*from command line \\(--set renderer.present_mode=fifo\\)" --expect-code 0)
  add_test(NAME ${demo}_settings_flag_beats_user_file COMMAND ${check} --work ${work}_flag_beats_user_file --kind regex "--user-file=[renderer]\npresent_mode = fifo\n" --app ${demo} --arg --no-vsync --arg --list-settings
    --expect "renderer.present_mode +immediate +default fifo +from command line \\(--no-vsync\\)" --expect-code 0)
  add_test(NAME ${demo}_settings_bad_key COMMAND ${check} --work ${work}_bad_key --kind regex --arg --set --arg renderer.widht=1 --arg --list-settings
    --expect "did you mean 'renderer.width'" --expect-code 2)
  add_test(NAME ${demo}_settings_bad_value COMMAND ${check} --work ${work}_bad_value --kind regex --arg --set --arg renderer.width=wide --arg --list-settings
    --expect "command line: renderer.width: bad value" --expect-code 2)
  add_test(NAME ${demo}_settings_save_reproduce COMMAND ${check} --work ${work}_save_reproduce --kind reproduce --arg --set --arg renderer.width=96 --arg --set --arg renderer.height=64 --arg --no-vsync
    --expect "\\[renderer\\].*height = 64.*present_mode = \"?immediate\"?.*width = 96"
    --expect-listing "renderer.height +64 +default 0 +from [^\n]*saved.cfg \\(line [0-9]+\\).*renderer.present_mode +immediate .*renderer.width +96 +default 0 +from [^\n]*saved.cfg")
  set_tests_properties(${demo}_settings_list ${demo}_settings_help ${demo}_settings_set_every_type ${demo}_settings_environment ${demo}_settings_old_flags
    ${demo}_settings_bad_key ${demo}_settings_bad_value ${demo}_settings_save_reproduce ${demo}_settings_legacy_flag_yields ${demo}_settings_flag_beats_user_file PROPERTIES LABELS "demo")
  engine_label_tests(${demo}_settings_list ${demo}_settings_help ${demo}_settings_set_every_type ${demo}_settings_environment ${demo}_settings_old_flags
    ${demo}_settings_bad_key ${demo}_settings_bad_value ${demo}_settings_save_reproduce ${demo}_settings_legacy_flag_yields ${demo}_settings_flag_beats_user_file)
endfunction()

# The demos' tests run with a user profile of their own in the build tree: the user's settings file is read from it and the crash handler's
# directory is made in it, never in the developer's (Day 161). The settings checks above use a private one per test as well.
set(_profile "${ENGINE_TEST_TMP_DIR}/profile")
if(WIN32)
  set(DEMO_PROFILE_ENV "APPDATA=${_profile}/roaming;LOCALAPPDATA=${_profile}/local")
  file(MAKE_DIRECTORY "${_profile}/roaming" "${_profile}/local")
elseif(APPLE)
  # macOS keeps the user's settings and the crash database under $HOME/Library/Application Support (Phase 21 Days 288, 298): a private HOME.
  # Metal's API and shader validation too (Phase 21 Day 307): Metal reads them at process start, so a demo's --validation alone is advisory.
  set(DEMO_PROFILE_ENV "HOME=${_profile}/home;MTL_DEBUG_LAYER=1;MTL_DEBUG_LAYER_ERROR_MODE=assert;MTL_SHADER_VALIDATION=1")
  file(MAKE_DIRECTORY "${_profile}/home")
else()
  set(DEMO_PROFILE_ENV "XDG_CONFIG_HOME=${_profile}/config;XDG_STATE_HOME=${_profile}/state")
  file(MAKE_DIRECTORY "${_profile}/config" "${_profile}/state")
endif()

add_subdirectory(hello_window)
add_subdirectory(input_probe)
add_subdirectory(rhi_demo)
add_subdirectory(rhi_bench)
add_subdirectory(renderer_demo)
add_subdirectory(physics_demo)
add_subdirectory(render_features_demo)  # Phase 28 Day 493
add_subdirectory(render_features_bench)  # Phase 28 Day 504
add_subdirectory(renderer_bench)
add_subdirectory(ecs_bench)
add_subdirectory(physics_bench)  # Phase 25 Day 412
add_subdirectory(container_bench)  # the container audit series, Day 1
add_subdirectory(audio_bench)  # Phase 26 Day 442
add_subdirectory(spatial_demo)
add_subdirectory(storage_demo)
add_subdirectory(asset_demo)  # Phase 22 Day 339: the glTF import demo (a run-time import)
add_subdirectory(model_viewer)  # maintenance (2026-11-19): a glTF/GLB model viewer in a window
add_subdirectory(net_demo)  # Phase 20 Day 281 (macOS from Phase 21 Day 310)
add_subdirectory(ui_demo)

# The README's "Settings options" block must be the settings part of --help (so the documentation cannot drift from the registry).
function(demo_readme_test demo)
  add_test(NAME ${demo}_readme_current COMMAND demo_checks --mode readme_current --help ${CMAKE_SOURCE_DIR}/game/${demo}/help.golden --readme ${CMAKE_SOURCE_DIR}/game/${demo}/README.md)
  set_tests_properties(${demo}_readme_current PROPERTIES LABELS "demo;docs")
  engine_label_tests(${demo}_readme_current)
endfunction()
demo_readme_test(rhi_demo)
demo_readme_test(renderer_demo)
demo_readme_test(ui_demo)
