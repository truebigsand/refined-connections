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
    'G_DEBUG=fatal-warnings',
  ],
  depends: rc_resources,
)
