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

#ifndef INIT_SIGTYPES_H
#define INIT_SIGTYPES_H

#include <signal.h>
#include <stddef.h>

typedef enum {
	ACTION_NORMAL,
	ACTION_REAP,
	ACTION_ALARM,
	ACTION_REBOOT,
	ACTION_HALT,
	ACTION_POWEROFF
} action_t;

static inline void sigUnblock(void) {
	sigset_t empty;
	sigemptyset(&empty);
	sigprocmask(SIG_SETMASK, &empty, NULL);
}

extern volatile sig_atomic_t reaped, stopsys_condition, alarmTriggered;
extern sigset_t blockMask, waitMask;

#endif // INIT_SIGTYPES_H
