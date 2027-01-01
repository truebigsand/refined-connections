rc_pure_sources = files(
  'rdp/rdp-layout.c',
  'rdp/rdp-input.c',
  'rdp/rdp-session-options.c',
)

rc_inc = include_directories('.')

rc_pure_lib = static_library('rc-pure',
  rc_pure_sources,
  include_directories: top_inc,
  dependencies: dependency('glib-2.0'),
)

cc = meson.get_compiler('c')
math_dep = cc.find_library('m', required: false)

rc_deps = [
  dependency('gio-2.0'),
  dependency('gtk4', version: '>= 4.12'),
  dependency('libadwaita-1', version: '>= 1.6'),
  dependency('freerdp-client3', version: '>= 3.0'),
  dependency('freerdp3', version: '>= 3.0'),
  dependency('winpr3', version: '>= 3.0'),
  dependency('libsecret-1', version: '>= 0.20'),
  math_dep,
]

rc_app_sources = files(
  'rc-application.c',
  'rc-window.c',
  'rc-connect-dialog.c',
  'rc-monitor-layout.c',
  'rc-session-page.c',
  'rc-session-view.c',
  'rc-cert-store.c',
  'rc-connection.c',
  'rc-connection-store.c',
  'rc-credential-store.c',
  'rc-gnome-import.c',
  'rdp/rdp-engine.c',
  'rdp/rdp-clipboard.c',
)

rc_lib = static_library('rc-app',
  rc_app_sources,
  include_directories: [top_inc, rc_inc],
  dependencies: rc_deps,
)

executable('refined-connections',
  files('main.c'),
  rc_resources,
  link_with: [rc_lib, rc_pure_lib],
  include_directories: [top_inc, rc_inc],
  dependencies: rc_deps,
  install: true,
)
