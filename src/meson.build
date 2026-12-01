# Meson build file for everything written in C.

# SPDX-License-Identifier: AGPL-3.0-or-later
# Copyright (C) 2026 BLT Sandwich

# This program is free software: you can redistribute it and/or modify
# it under the terms of the GNU Affero General Public License as published by
# the Free Software Foundation, either version 3 of the License, or
# (at your option) any later version.

# This program is distributed in the hope that it will be useful,
# but WITHOUT ANY WARRANTY; without even the implied warranty of
# MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
# GNU Affero General Public License for more details.

# You should have received a copy of the GNU Affero General Public License
# along with this program.  If not, see <https://www.gnu.org/licenses/>.

config = configuration_data()
config.set_quoted(
  'S2_STOPSYS',
  get_option('prefix') / get_option('libexecdir') / 'stage2stopsys'
)
config.set_quoted(
  'SUEXEC',
  get_option('prefix') / get_option('libexecdir') / 'suexec'
)
config.set_quoted('RC', get_option('sysconfdir') / 'rc')
config.set_quoted('RC_SHUT', get_option('sysconfdir') / 'rc.shutdown')
config.set_quoted('RC_CONS', get_option('sysconfdir') / 'rc.consoles')
if get_option('su_rc_exec')
  config.set('SU_RC_EXEC', 1)
else
  config.set('SU_RC_EXEC', 0)
endif

# Set some BSD-specific functions if they exist
if cc.has_function('revoke', prefix: '#include <unistd.h>', required: false)
  config.set('HAVE_REVOKE', 1)
endif
if cc.has_function('setlogin', prefix: '#include <unistd.h>', required: false)
  config.set('HAVE_SETLOGIN', 1)
endif

# vdprintf absolutely has to exist, we don't compile without it
cc.has_function('vdprintf', required: true)

configure_file(
  output: 'config.h',
  configuration: config,
  macro_name: 'INIT_CONFIG_H'
)

executable(
  'init', 'main.c', 'rc.c', 'tty.c', 'shutdown.c',
  include_directories: includes,
  install: true,
  install_dir: get_option('sbindir')
)
