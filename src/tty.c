// Logic for console spawning and message broadcasting.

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

// NOTE: AI was used in the writing of this file and its corresponding header file.
// However, the author can assure you that this code has been thoroughly studied and tested by the author,
// and has proven to be fully functional without major bugs.
// Do note that further testing is encouraged for anybody who uses this program.

#include "configdef.h"
#include "tty.h"
#include "sigtypes.h"
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>
#include <unistd.h>
#include <stdarg.h>
#include <sys/ioctl.h>
#include <sys/stat.h>
#include <stdbool.h>
#include <errno.h>

console_t consoles[MAX_CONSOLES];
int nConsoles = 0;

// This is used throughout init, all it does is open /dev/console, do a formatted write to it, and then close it
void broadcast(const char *restrict format, ...) {
	va_list args;
	va_start(args, format);
	const int fd = open("/dev/console", O_WRONLY);
	if (fd != -1) {
		// Yes I'm aware vdprintf isn't fully portable, but every libc I've thrown this at has it, so that's good enough for now
		vdprintf(fd, format, args);
		close(fd);
	}
	va_end(args);
}

// Some basic utility functions
static void trimLF(char *s) {
	size_t n = strlen(s);
	if (n && s[n - 1] == '\n') s[n - 1] = '\0';
}

// Very strict around these parts as to what counts as a tty!
static bool ttyExists(const char *path) {
	struct stat st;
	if (stat(path, &st) != 0)
		return false;
	
	if (!S_ISCHR(st.st_mode))
		return false;

	if (access(path, R_OK | W_OK) != 0)
		return false;

	return true;
}

// This is where rc.consoles is actually parsed and loaded into the array of console_t structs
int loadConsoles(const char *path) {
	FILE *const f = fopen(path, "r");
	if (!f) return -1;

	char line[1024];
	int n = 0;

	while (fgets(line, sizeof(line), f) && n < MAX_CONSOLES) {
		trimLF(line);
		const char *p = line;
		while (isspace((unsigned char)*p)) p++;
		if (*p == '\0' || *p == '#') continue;

		char device[64], enabled[8], modeStr[8], prog[512];
		// Using sscanf is scary, but every variable is properly length-guarded,
		// although no checks for truncation are done (again, for future me to deal with)
		const int matched = sscanf(p, "%63[^;];%7[^;];%7[^;];%511[^\n]",
			device, enabled, modeStr, prog);
		if (matched != 4) {
			// If every line is malformed, it'll treat it as empty
			broadcast("rc.consoles: malformed line %s, skipping\n", p);
			continue;
		}

		console_t *const c = &consoles[n];
		memset(c, 0, sizeof(*c));
		snprintf(c->device, sizeof(c->device), "%s", device);
		// Check for valid column 2 entries
		if (
			enabled[0] == 'Y' ||
			enabled[0] == 'y' ||
			enabled[0] == 'E' ||
			enabled[0] == 'e' ||
			enabled[0] == 'N' ||
			enabled[0] == 'n'
		) snprintf(c->enabled, sizeof(c->enabled), "%s", enabled);
		else {
			broadcast("rc.consoles: line %s column 2 incorrect, skipping\n", p);
			continue;
		}
		// Check if we should even bother to register this tty
		if (c->enabled[0] == 'E' || c->enabled[0] == 'e') { // Only keep going if the tty exists
			if (!ttyExists(c->device)) continue;
		} else if (c->enabled[0] == 'N' || c->enabled[0] == 'n') // tty is disabled
			continue;
		// How is the lifecycle of the tty handled?
		c->mode = (modeStr[0] == 'R' || modeStr[0] == 'r') // Respawn if the process ever exits
			    ? SPAWN_REPEAT :
			    (modeStr[0] == 'S' || modeStr[0] == 's') // Only spawn once and never again
			    ? SPAWN_ONCE :
			    (modeStr[0] == 'A' || modeStr[0] == 'a') // Same as respawn, but wait for user to press enter before executing
			    ? SPAWN_ASK : SPAWN_ERR; // Everything else is an error
		if (c->mode == SPAWN_ERR) {
			broadcast("rc.consoles: line %s column 3 incorrect, skipping\n", p);
			continue;
		}
		// Check if the actual program to run isn't just whitespace
		const char *spacePtr = prog;
		while (isspace((unsigned char) *spacePtr)) spacePtr++;
		if (*spacePtr == '\0') {
			broadcast("rc.consoles: line %s column 4 empty, skipping\n", p);
			continue;
		}

		snprintf(c->prog, sizeof(c->prog), "%s", prog);
		c->pid = -1;
		c->defer = false;
		c->attempts = 0;
		n++;
	}

	fclose(f);
	nConsoles = n;
	return n;
}

// Despite the name, the program launched doesn't have to be getty, just a legacy name from when getty WAS hardcoded
static bool execGetty(console_t *c) {
	int err;
	const pid_t childPID = fork();
	if (childPID < 0) {
		err = errno;
		if (c->attempts == 0)
			broadcast("init: %s fork failed: %s\n", c->device, strerror(err));
		return false;
	} else if (childPID > 0) {
		// This is basically treated as if it were a daemon, so we just record the child PID in the console struct and immediately exit
		c->pid = childPID;
		return true;
	} else {
		sigUnblock();
		char prog[513];
		snprintf(prog, sizeof(prog), "%s", c->prog);
		char *args[513];
		int count = 0;
		char *tokPtr;
		for (char *tok = strtok_r(prog, " \t", &tokPtr); tok != NULL; tok = strtok_r(NULL, " \t", &tokPtr)) args[count++] = tok;
		args[count] = NULL;

		// If somehow the loadConsoles check for an empty program line fails, we also check here
		if (count == 0) {
			broadcast("init: %s has an empty program string\n", c->device);
			_exit(1);
		}
		
		// We need to completely detach from init, so that involves getting a new session id and controlling terminal
#ifdef HAVE_REVOKE
		// revoke(2) doesn't exist on linux, but it's needed on the BSDs
		revoke(c->device);
#endif
		setsid();
#ifdef HAVE_SETLOGIN
		// Same deal here with setlogin(2)
		setlogin("root");
#endif

		// We open the tty specified in the device field of the console struct
		const int fd = open(c->device, O_RDWR | O_NOCTTY);
		if (fd < 0) {
			err = errno;
			broadcast("init: console open failed: %s\n", strerror(err));
			_exit(1);
		}
		// And take over the tty (I checked, this is portable)
		if (ioctl(fd, TIOCSCTTY, 0) < 0) {
			err = errno;
			broadcast("init: console takeover failed: %s\n", strerror(err));
			_exit(1);
		}
		// Open stdio on the console (in case the called program can't do that itself)
		dup2(fd, STDIN_FILENO);
		dup2(fd, STDOUT_FILENO);
		dup2(fd, STDERR_FILENO);
		if (fd > STDERR_FILENO) close(fd);
		// This is where that spawn ask logic comes into play
		if (c->mode == SPAWN_ASK) {
			write(STDOUT_FILENO, "Press enter to continue... ", 27);
			int userIn = getchar();
			while (userIn != '\n') {
				if (userIn < 0) {
					broadcast("\nEnd of file reached, continuing\n");
					break;
				}
				userIn = getchar();
			}
		}
		execv(args[0], args);
		err = errno;
		broadcast("init: console execv failed: %s\n", strerror(err));
		_exit(1);
	}
}

// Basically we try to spawn the console, and if it fails, we try again in 1 second (spawned from the main loop so as not to block it here)
static void tryConsole(console_t *c) {
	if (execGetty(c)) {
		c->defer = false;
		c->attempts = 0;
		return;
	}
	c->attempts++;
	c->defer = true;
	alarm(1);
}

// And this is where it's retried
void retryConsoles(void) {
	for (int i = 0; i < nConsoles; i++) {
		if(consoles[i].defer)
			tryConsole(&consoles[i]);
	}
}

// Spawn consoles on the consoles that were loaded in from loadConsoles
void spawnConsoles(void) {
	for (int i = 0; i < nConsoles; i++)
		tryConsole(&consoles[i]);
}

// Process reaping, was offloaded here to also implement tty respawn logic
void consoleExit(pid_t reapPID) {
	for (int i = 0; i < nConsoles; i++) {
		if (consoles[i].pid != reapPID) continue;
		consoles[i].pid = -1;
		if (consoles[i].mode == SPAWN_REPEAT || consoles[i].mode == SPAWN_ASK)
			tryConsole(&consoles[i]);
		return;
	}
}
