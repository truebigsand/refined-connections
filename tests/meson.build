test_layout = executable('test-layout',
  'test-layout.c',
  link_with: rc_pure_lib,
  include_directories: [top_inc, rc_inc],
  dependencies: dependency('glib-2.0'),
)
test('layout', test_layout)

test_input = executable('test-input',
  'test-input.c',
  link_with: rc_pure_lib,
  include_directories: [top_inc, rc_inc],
  dependencies: dependency('glib-2.0'),
)
test('input', test_input)

test_store = executable('test-connection-store',
  'test-connection-store.c',
  link_with: [rc_lib, rc_pure_lib],
  include_directories: [top_inc, rc_inc],
  dependencies: rc_deps,
)
test('connection-store', test_store)

test_ui = executable('test-ui',
  'test-ui.c',
  rc_resources,
  link_with: [rc_lib, rc_pure_lib],
  include_directories: [top_inc, rc_inc],
  dependencies: rc_deps,
)
test('ui-templates', test_ui,
  env: [
    'GSETTINGS_SCHEMA_DIR=' + join_paths(meson.project_build_root(), 'data'),
    'XDG_CONFIG_HOME=' + join_paths(meson.current_build_dir(), 'config-home'),
    'G_DEBUG=fatal-warnings',
  ],
  depends: rc_resources,
)
