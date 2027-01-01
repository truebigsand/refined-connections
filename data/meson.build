rc_resources = gnome.compile_resources(
  'rc-resources',
  'refined-connections.gresource.xml',
  source_dir: meson.current_source_dir(),
  c_name: 'rc',
)

# GSettings schema
gnome.compile_schemas(depend_files: files('io.github.truebigsand.RefinedConnections.gschema.xml'))
install_data(
  'io.github.truebigsand.RefinedConnections.gschema.xml',
  install_dir: schema_dir,
)

# Desktop entry
i18n.merge_file(
  input: 'io.github.truebigsand.RefinedConnections.desktop.in',
  output: app_id + '.desktop',
  type: 'desktop',
  po_dir: po_dir,
  install: true,
  install_dir: join_paths(get_option('datadir'), 'applications'),
)

# Application icon
install_data(
  'icons/scalable/apps/' + app_id + '.svg',
  install_dir: join_paths(get_option('datadir'), 'icons', 'hicolor', 'scalable', 'apps'),
)
