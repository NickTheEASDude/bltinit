// The functions that invoke rc and rc.shutdown for service handling.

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

#include "scripts.h"
#include "action.h"
#include "tty.h"
#include "rc.h"
#include "shutdown.h"
#include <stdio.h>
#include <string.h>
#include <fcntl.h>
#include <unistd.h>
#include <sys/wait.h>
#include <sys/ioctl.h>
#include <signal.h>
#include <errno.h>
#include <stdbool.h>
extern volatile sig_atomic_t stopsys_condition;

bool startServices(const char *rcType) {
	int err;
	int attempts = 5;
retry:;
	pid_t services = fork();
	if (services < 0) {
		// This should never happen, and if it does, there's not much we can do, so we write what happened, and we launch a shell
		err = errno;
		if (--attempts > 0) {
			ksleep(1);
			goto retry;
		}
		broadcast("FATAL: Forking for %s failed: %s\n", RC, strerror(err));
		broadcast("Falling back to /bin/sh as PID 1. You're on your own...\n");
		sigUnblock();
		int fd = open("/dev/console", O_RDWR);
		if (fd >= 0) {
			dup2(fd, STDIN_FILENO);
			dup2(fd, STDOUT_FILENO);
			dup2(fd, STDERR_FILENO);
			if (fd > STDERR_FILENO) close(fd);
		}
		execl("/bin/sh", "/bin/sh", (char *) NULL);
		_exit(1);
	} else if (services > 0) {
		pid_t reapedServices;
		int status = -1;
		while ((reapedServices = waitpid(-1, &status, 0)) != services) {
			if (reapedServices < 0) {
				if (errno == ECHILD)
					break;
				continue;
			}
		}
		if (WIFEXITED(status) && WEXITSTATUS(status) == 0)
			return true;
		else
			return false;
	} else {
		sigUnblock();
		// We closed stdio when init was first executed, so we need to re-open it every time we exec a shell script
		int fd = open("/dev/console", O_RDWR);
		if (fd != -1) {
			dup2(fd, STDIN_FILENO);
			dup2(fd, STDOUT_FILENO);
			dup2(fd, STDERR_FILENO);
			if (fd > STDERR_FILENO) close(fd);
		}
		if (rcType == NULL) execl("/bin/sh", "/bin/sh", RC, (char *) NULL);
		else execl("/bin/sh", "/bin/sh", RC, rcType, (char *) NULL);
		int err = errno;
		broadcast("init: rc execl failed: %s\n", strerror(err));
		_exit(1);
	}
}

void suexec(void) {
	int err;
	int attempts = 5;
retry:;
	pid_t suPID = fork();
	if (suPID < 0) {
		// Again, this should never happen, but we still need a fallback, so we use the same fallback as with startServices
		err = errno;
		if (--attempts > 0) {
			ksleep(1);
			goto retry;
		}
		broadcast("FATAL: Forking for %s failed: %s\n", SUEXEC, strerror(err));
		broadcast("Falling back to /bin/sh as PID 1. You're on your own...\n");
		sigUnblock();
		int fd = open("/dev/console", O_RDWR);
		if (fd >= 0) {
			dup2(fd, STDIN_FILENO);
			dup2(fd, STDOUT_FILENO);
			dup2(fd, STDERR_FILENO);
			if (fd > STDERR_FILENO) close(fd);
		}
		execl("/bin/sh", "/bin/sh", (char *) NULL);
		_exit(1);
	} else if (suPID > 0) {
		// This is another one of those things where a standard wait loop just won't work, so we use sets like in the main loop
		sigset_t blockMask, waitMask;
		sigemptyset(&blockMask);
		sigaddset(&blockMask, SIGINT);
		sigaddset(&blockMask, SIGUSR1);
		sigaddset(&blockMask, SIGUSR2);
		sigaddset(&blockMask, SIGCHLD);
		sigemptyset(&waitMask);
		sigprocmask(SIG_BLOCK, &blockMask, NULL);

		// We enter a reaping loop much like the main one
		for (;;) {
			pid_t reapedChild;
			while ((reapedChild = waitpid(-1, NULL, WNOHANG)) > 0) {
				if (reapedChild == suPID) goto done;
			}
			if (stopsys_condition != ACTION_NORMAL) {
				if (kill(-suPID, SIGHUP) < 0) kill(suPID, SIGHUP);
				goto done;
			}
			sigsuspend(&waitMask);
		}
	done:;
		sigprocmask(SIG_UNBLOCK, &blockMask, NULL);
	} else {
		// Just like with spawning a getty instance, we need to completely detach from init, so we do the same dance as it
		sigUnblock();
		setsid();
		// Again, same deal, stdio doesn't exist, we have to open it ourselves
		int fd = open("/dev/console", O_RDWR);
		if (fd != -1) {
			// We don't care if we can't take control of the terminal fully, since a basic shell doesn't need it
			// (job control won't exist, but that should be fine for basic maintenance)
			ioctl(fd, TIOCSCTTY, 0);
			dup2(fd, STDIN_FILENO);
			dup2(fd, STDOUT_FILENO);
			dup2(fd, STDERR_FILENO);
			if (fd > STDERR_FILENO) close(fd);
		}
		execl("/bin/sh", "/bin/sh", SUEXEC, (char *) NULL);
		int err = errno;
		broadcast("init: rc execl failed: %s\n", strerror(err));
		_exit(1);
	}
}
void stopServices(const char *restrict msg) {
	int err;
	int attempts = 5;
retry:;
	pid_t services = fork();
	if (services < 0) {
		// Slightly different failure mode here, since something like a fork bomb could cause failure here
		err = errno;
		if (--attempts > 0) {
			waitpid(-1, NULL, WNOHANG);
			ksleep(1);
			goto retry;
		}
		broadcast("FAILURE: Forking for %s failed: %s\n", RC_SHUT, strerror(err));
		broadcast("Continuing shutdown, note all active system services are still running\n");
		return;
	} else if (services > 0) {
		pid_t reapedServices;
		while ((reapedServices = waitpid(-1, NULL, 0)) != services) {
			if (reapedServices < 0) {
				if (errno == ECHILD)
					break;
				continue;
			}
		}
	} else {
		sigUnblock();
		// I think you get the point now...
		int fd = open("/dev/console", O_RDWR);
		if (fd != -1) {
			dup2(fd, STDIN_FILENO);
			dup2(fd, STDOUT_FILENO);
			dup2(fd, STDERR_FILENO);
			if (fd > STDERR_FILENO) close(fd);
		}
		execl("/bin/sh", "/bin/sh", RC_SHUT, msg, (char *) NULL);
		int err = errno;
		broadcast("init: rc.shutdown execl failed: %s\n", strerror(err));
		_exit(1);
	}
}
