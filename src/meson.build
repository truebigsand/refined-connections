rc_sources = files(
  'main.c',
  'rc-application.c',
  'rc-window.c',
)

rc_deps = [
  dependency('gio-2.0'),
  dependency('gtk4', version: '>= 4.12'),
  dependency('libadwaita-1', version: '>= 1.6'),
]

executable('refined-connections',
  rc_sources,
  rc_resources,
  include_directories: top_inc,
  dependencies: rc_deps,
  install: true,
)
