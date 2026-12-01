// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 BLT Sandwich

// This program is free software: you can redistribute it and/or modify
// it under the terms of the GNU Affero General Public License as published by
// the Free Software Foundation, either version 3 of the License, or
// (at your option) any later version.*

// This program is distributed in the hope that it will be useful,
// but WITHOUT ANY WARRANTY; without even the implied warranty of
// MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
// GNU Affero General Public License for more details.

// You should have received a copy of the GNU Affero General Public License
// along with this program.  If not, see <https://www.gnu.org/licenses/>.

#ifndef INIT_STATE_H
#define INIT_STATE_H

#include <sys/types.h>

typedef enum {
	STATE_BOOTUP,
	STATE_SINGLE,
	STATE_RUNCOM,
	STATE_CSPAWN,
	STATE_NORMAL,
	STATE_CKILL,
	STATE_STOPSYS,
	STATE_REEXEC
} state_t;
typedef enum {
	SINGLE_TEMP,
	SINGLE_PERM
} suser_t;

#endif // INIT_STATE_H
