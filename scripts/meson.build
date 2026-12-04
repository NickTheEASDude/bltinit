# Meson build file for all the scripts.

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

script_config = configuration_data()
script_config.set('sysconfdir', get_option('sysconfdir'))
script_config.set('localstatedir', get_option('localstatedir'))
script_config.set(
  'sbindir',
  get_option('prefix') / get_option('sbindir')
)


if get_option('enable_color_output')
  script_config.set('CRST', '\e[0m')
  script_config.set('CBOLD', '\e[0;1m')
  script_config.set('CPASS', '\e[0;1;92m')
  script_config.set('CFAIL', '\e[0;1;31m')
  script_config.set('CWARN', '\e[0;1;33m')
  script_config.set('ANSICOLOR', '\e[${ANSI_COLOR}m')
else
  script_config.set('CRST', '')
  script_config.set('CBOLD', '')
  script_config.set('CPASS', '')
  script_config.set('CFAIL', '')
  script_config.set('CWARN', '')
  script_config.set('ANSICOLOR', '')
endif

if get_option('build_init')
  install_data(
    'stopsys',
    install_dir: get_option('sbindir'),
    install_mode: ['rwxr-xr-x', 0, 0]
  )
  foreach link: ['reboot', 'halt', 'poweroff']
    install_symlink(
      link,
      pointing_to: 'stopsys',
      install_dir: get_option('sbindir')
    )
  endforeach
endif

datafiles={}
foreach rc_gen: ['rc', 'rc.shutdown', 'rc.subr', 'sysinit', 'suexec']
  datafiles = datafiles + {
    rc_gen: configure_file(
      input: rc_gen + '.in',
      output: rc_gen,
      configuration: script_config
    )
  }
endforeach
if get_option('install_rc_framework')
  install_data(
    'rcorder',
    install_dir: get_option('sbindir'),
    install_mode: ['rwxr-xr-x', 0, 0]
  )
  install_data(
    datafiles['rc'], datafiles['rc.shutdown'],
    install_dir: get_option('sysconfdir'),
    install_mode: ['rwxr-xr-x', 0, 0]
  )
  install_data(
    datafiles['rc.subr'],
    install_dir: get_option('sysconfdir'),
    install_mode: ['rw-r--r--', 0, 0]
  )
  if get_option('install_sysinit')
    install_data(
     datafiles['sysinit'],
      install_dir: get_option('sysconfdir') / 'rc.d',
      install_mode: ['rwxr-xr-x', 0, 0]
    )
  endif
else
  warning('Not installing rc framework. Please remember to provide rc and rc.shutdown in ' + get_option('sysconfdir'))
endif
install_data(
  'stage2stopsys',
  install_dir: get_option('libexecdir'),
  install_mode: ['rwxr-xr-x', 0, 0]
)
install_data(
  datafiles['suexec'],
  install_dir: get_option('libexecdir'),
  install_mode: ['rwxr-xr-x', 0, 0]
)
