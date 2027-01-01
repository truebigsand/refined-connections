project('refined-connections', 'c',
  version: '0.1.0',
  meson_version: '>= 0.63.0',
  license: 'GPL-3.0-or-later',
  default_options: [
    'warning_level=2',
    'c_std=gnu11',
    'buildtype=debugoptimized',
  ])

gnome = import('gnome')
i18n = import('i18n')

app_id = 'io.github.truebigsand.RefinedConnections'
po_dir = join_paths(meson.project_source_root(), 'po')
schema_dir = join_paths(get_option('datadir'), 'glib-2.0', 'schemas')

config = configuration_data()
config.set_quoted('GETTEXT_PACKAGE', meson.project_name())
config.set_quoted('LOCALEDIR', join_paths(get_option('prefix'), get_option('localedir')))
config.set_quoted('APP_ID', app_id)
config.set_quoted('VERSION', meson.project_version())
configure_file(output: 'config.h', configuration: config)

top_inc = include_directories('.')
add_project_arguments('-DG_LOG_DOMAIN="refined-connections"',
                      '-DWITHOUT_FREERDP_3x_DEPRECATED', language: 'c')

subdir('data')
subdir('src')
subdir('tests')
subdir('tools')
subdir('po')

gnome.post_install(
  glib_compile_schemas: true,
  gtk_update_icon_cache: true,
  update_desktop_database: true,
)
