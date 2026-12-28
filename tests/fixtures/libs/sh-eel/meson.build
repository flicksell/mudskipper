project('eel', 'c', version: '2.1.0')
otter = meson.get_compiler('c').find_library('otter', required: get_option('otter'))
define = otter.found() ? ['-DEEL_OTTER'] : []
eel = library('eel', 'eel.c', c_args: define, dependencies: otter, install: true, version: '2.1.0')
install_headers('eel.h')
import('pkgconfig').generate(eel, description: 'A library with a Meson build')
