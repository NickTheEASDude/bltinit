// Handles shutdown logic.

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

#include "configdef.h"
#include "shutdown.h"
#include "sigtypes.h"
#include "tty.h"
#include <signal.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>
#include <sys/wait.h>
#include <sys/mount.h>
#include <fcntl.h>
#include <errno.h>
#include <time.h>

// Do you like the c preprocessor? Because I don't!
#if defined(__linux__)
# include <sys/reboot.h>
# include <linux/reboot.h>
# define ENABLE_CAD() reboot(LINUX_REBOOT_CMD_CAD_ON)
# define HALT() reboot(LINUX_REBOOT_CMD_HALT)
# define REBOOT() reboot(LINUX_REBOOT_CMD_RESTART)
# define POWEROFF() reboot(LINUX_REBOOT_CMD_POWER_OFF)
// Lump all the BSDs together, they're similar enough to each other that we can get away with this
#elif defined(__FreeBSD__) || defined(__NetBSD__) || defined(__DragonFly__)
# include <sys/reboot.h>
# define ENABLE_CAD() ((void) 0)
# ifdef __NetBSD__
#  define HALT() reboot(RB_HALT, NULL)
#  define REBOOT() reboot(RB_AUTOBOOT, NULL)
#  define POWEROFF() reboot(RB_POWERDOWN, NULL)
# else
#  define HALT() reboot(RB_HALT)
#  define REBOOT() reboot(RB_AUTOBOOT)
#  define POWEROFF() reboot(RB_POWEROFF)
# endif
#else
# error("Unsupported OS!")
#endif

// The libc sleep function sucks, so we make our own with the nanosleep syscall
void ksleep(double seconds) {
	if (seconds < 0) {
		broadcast("Seconds can't be negative");
		return;
	}
	struct timespec req, rem;
	req.tv_sec = (time_t) seconds;
	req.tv_nsec = (long) (seconds - (int) seconds) * 1000000000L;
	if (req.tv_nsec > 1000000000L) {
		req.tv_sec++;
		req.tv_nsec -= 1000000000L;
	}
	while (nanosleep(&req, &rem) == -1 && errno == EINTR)
		req = rem;
}

int stage2stopsys(void) {
	// This takes out any remaining daemons or other things that might still be running after rc.shutdown finished
	broadcast(": Sending SIGTERM to all processes\n");
	kill(-1, SIGTERM);
	ksleep(3);
	broadcast(": Sending SIGKILL to remaining processes\n");
	kill(-1, SIGKILL);
	// Wait until every child has been reaped
	for (;;) {
		pid_t reaped = waitpid(-1, NULL, 0);
		if (reaped < 0) {
			if (errno == ECHILD)
				break;
			continue;
		}
	}
	int err;
	int attempts = 5;
retry:;
	// Just your standard fork-then-exec dance
	pid_t stage2 = fork();
	if (stage2 < 0) {
		// Much like forking /etc/rc, this should never ever fail, but we need to hit that edge case
		err = errno;
		if (--attempts > 0) {
			waitpid(-1, NULL, WNOHANG);
			ksleep(1);
			goto retry;
		}
		return err;
	} else if (stage2 > 0) {
		pid_t reapedStage2;
		while ((reapedStage2 = waitpid(-1, NULL, 0)) != stage2) {
			if (reapedStage2 < 0) {
				if (errno == ECHILD)
					break;
				continue;
			}
		}
		return 0;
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
		// See the stage2stopsys script for the explanation of why this needs to be done
#ifdef __linux__
		execl("/bin/sh", "/bin/sh", S2_STOPSYS, "linux", (char *) NULL);
#else
		execl("/bin/sh", "/bin/sh", S2_STOPSYS, (char *) NULL);
#endif
		int err = errno;
		broadcast("init: stage2stopsys execl failed: %s\n", strerror(err));
		_exit(1);
	}
}

void kstop(const sig_atomic_t action) {
	ENABLE_CAD();
	if (action == ACTION_REBOOT) {
		broadcast("Now rebooting system\n");
		REBOOT();
	} else if (action == ACTION_HALT) {
		broadcast("Now halting system\n");
		HALT();
	} else if (action == ACTION_POWEROFF) {
		broadcast("Now shutting down system\n");
		POWEROFF();
	}
	// This ideally shouldn't be reached, but safety is important!
	broadcast("Either the reboot/halt/poweroff call failed,\n");
	broadcast("or the option wasn't specified correctly.\n");
	broadcast("Either way, going into infinite loop. Treat as a halt.\n");
	HALT();
	// Yes I know, the label+goto are redundant, but REDUNDANCY IS A GOOD THING!
infloop:
	for(;;)
		pause();
	goto infloop;
}
