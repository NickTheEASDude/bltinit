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

// NOTE: AI was used in the writing of this file and its corresponding C file.
// However, the author can assure you that this code has been thoroughly studied and tested by the author,
// and has proven to be fully functional without major bugs.
// Do note that further testing is encouraged for anybody who uses this program.

#ifndef INIT_TTY_H
#define INIT_TTY_H
#include <sys/types.h>
#include <stdbool.h>
#define MAX_CONSOLES 32

typedef enum { SPAWN_ONCE, SPAWN_REPEAT, SPAWN_ASK, SPAWN_ERR } smode_t;
typedef struct {
        char      device[64];
        char      enabled[8];
        smode_t   mode;
        char      prog[512];
        pid_t     pid;
	bool      defer;
	int       attempts;
} console_t;
extern console_t consoles[MAX_CONSOLES];
extern int nConsoles;
int loadConsoles(const char *path);
bool execGetty(console_t *c);
void retryConsoles(void);
void spawnConsoles(void);
void consoleExit(pid_t reapPID);
void broadcast(const char *restrict format, ...);
#endif
