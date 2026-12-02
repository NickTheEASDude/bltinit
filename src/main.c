// The main logic, contains the process reaping loop and signal handlers.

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
#include "tty.h"
#include "rc.h"
#include "sigtypes.h"
#include "shutdown.h"
#include "state.h"
#include <unistd.h>
#include <fcntl.h>
#include <sys/wait.h>
#include <signal.h>
#include <syslog.h>
#include <string.h>
#include <stdbool.h>
#include <time.h>
#include <errno.h>

#ifdef __linux__
# include <sys/reboot.h>
# include <sys/mount.h>
# include <linux/reboot.h>
#endif

// These are for the signal handlers
volatile sig_atomic_t reaped = ACTION_NORMAL;
volatile sig_atomic_t stopsys_condition = ACTION_NORMAL;
volatile sig_atomic_t alarmTriggered = ACTION_NORMAL;
sigset_t blockMask, waitMask;

// The variables needed for the state machine
static state_t state = STATE_BOOTUP;
static suser_t single = SINGLE_TEMP;

// We only set the sig atomics in the handler to be thread safe
static void handleSignals(const int sig) {
	if (sig == SIGINT)
		stopsys_condition = ACTION_REBOOT;
	else if (sig == SIGUSR1)
		stopsys_condition = ACTION_POWEROFF;
	else if (sig == SIGUSR2)
		stopsys_condition = ACTION_HALT;
	else if (sig == SIGCHLD)
		reaped = ACTION_REAP;
	else if (sig == SIGALRM)
		alarmTriggered = ACTION_ALARM;
}

static bool checkStr(const int argc, char *const argv[], const char *cmpStr) {
	for (int index = 1; index < argc; index++) {
		if (strcmp(argv[index], cmpStr) == 0) return true;
	}
	return false;
}

int main(int argc, char *argv[]) {
	// There's no reason for a user to invoke this program, so we guard against that, since it could break things
	// (had to learn that the hard way...)
	if (getpid() != 1) {
		write(STDERR_FILENO, "This program must be run as PID 1 (init)\n", 41);
		return 1;
	}
	// Redirect stdio to null, needed if we want init messages to follow the virtual terminal
	const int fd = open("/dev/null", O_RDWR);
	if (fd != -1) {
		dup2(fd, STDIN_FILENO);
		dup2(fd, STDOUT_FILENO);
		dup2(fd, STDERR_FILENO);
		if (fd > STDERR_FILENO) close(fd);
	}

	// Set up the rcType variable here so that it isn't uninitialized
	const char *rcType = "autoboot";

	// Set up the main signal handler
	struct sigaction sa;
	sa.sa_handler = handleSignals;
	sigemptyset(&sa.sa_mask);
	sa.sa_flags = 0;
	sigaction(SIGINT, &sa, NULL);
	sigaction(SIGUSR1, &sa, NULL);
	sigaction(SIGUSR2, &sa, NULL);
	sigaction(SIGCHLD, &sa, NULL);
	sigaction(SIGALRM, &sa, NULL);

	// Set up signal sets for sigsuspend
	sigemptyset(&blockMask);
	sigaddset(&blockMask, SIGINT);
	sigaddset(&blockMask, SIGUSR1);
	sigaddset(&blockMask, SIGUSR2);
	sigaddset(&blockMask, SIGCHLD);
	sigaddset(&blockMask, SIGALRM);
	sigemptyset(&waitMask);

	// At this point we now enter a state machine, with each state being a different stage that the system could be in
	for (;;) {
		switch (state) {
		case STATE_BOOTUP: {
			// The initial state, this is where signal handlers are setup, and where checks for re-exec and single user are performed
			if (argc > 1 && strcmp(argv[1], "stopsys") == 0) {
				sa.sa_handler = SIG_IGN;
				sigaction(SIGINT, &sa, NULL);
				sigaction(SIGUSR1, &sa, NULL);
				sigaction(SIGUSR2, &sa, NULL);
				sigaction(SIGALRM, &sa, NULL);
				
				// This only executes during poweroff/reboot/halt,
				// see where the re-exec occurs for the explanation as to why this needs to be done
				if (argc > 2) {
					if (strcmp(argv[2], "reboot") == 0)
						stopsys_condition = ACTION_REBOOT;
					else if (strcmp(argv[2], "poweroff") == 0)
						stopsys_condition = ACTION_POWEROFF;
					else if (strcmp(argv[2], "halt") == 0)
						stopsys_condition = ACTION_HALT;
				}
				state = STATE_REEXEC;
				break;
			}
			// Some systems don't put init in its own session, so we do that here
			if (setsid() < 0) {
				const int err = errno;
				if (err != EPERM || getsid(0) != 1)
					broadcast("WARNING: setsid() failed: %s\n", strerror(err));
			}
	#ifdef HAVE_SETLOGIN
			// This call to setlogin is needed on BSD systems, otherwise some rc scripts or single user mode programs freak out
			setlogin("root");
	#endif
			// The BSDs do this for us, only linux needs to set this
	#ifdef __linux__
			reboot(LINUX_REBOOT_CMD_CAD_OFF);
	#endif

			// This checks if the user requested single user mode as a boot parameter
			const bool singleUser = (
				checkStr(argc, argv, "single") ||
				checkStr(argc, argv, "emergency") ||
				checkStr(argc, argv, "-s")
			);

			// Enter single-user state if the single user mode argv check passed
			if (singleUser) {
				// Start the single user mode rc services if SU_RC_EXEC is true
				if (SU_RC_EXEC && !startServices("single")) broadcast("WARNING: rc exited abnormally, ignoring\n");
				state = STATE_SINGLE;
				single = SINGLE_TEMP;
				break;
			}
			state = STATE_RUNCOM;
			break;
		} case STATE_SINGLE: {
			// Single user mode, start single user services (if enabled) & execute suexec, which usually starts a shell or sulogin
			broadcast("Entering single user mode\n");
			const time_t startTime = time(NULL);
			suexec();
			// stopsys_condition is still being caught here, so we skip straight to stopsys if it got set
			if (stopsys_condition != ACTION_NORMAL) {
				state = STATE_STOPSYS;
				break;
			}
			if (single == SINGLE_PERM) {
				// If this time bit wasn't here, there'd be a chance of throttling
				if (time(NULL) - startTime < 2) ksleep(1);
				// Also, we recheck stopsys_condition here because it might be set during sleep
				if (stopsys_condition != ACTION_NORMAL) state = STATE_STOPSYS;
				break;
			}
			rcType = SU_RC_EXEC ? "multi" : NULL;
			state = STATE_RUNCOM;
			break;
		} case STATE_RUNCOM: {
			// Initialize multi-user mode, start rc
			if (startServices(rcType) == false) {
				broadcast("FATAL: rc exited abnormally, falling back to single user mode\n");
				state = STATE_SINGLE;
				single = SINGLE_TEMP;
				break;
			}
			state = STATE_CSPAWN;
			break;
		} case STATE_CSPAWN: {
			// Load the multi-user consoles from rc.consoles
			broadcast("Spawning consoles\n");
			if (loadConsoles(RC_CONS) <= 0) {
				broadcast("ERROR: rc.consoles empty, spawning single user shell on main console\n");
				state = STATE_SINGLE;
				single = SINGLE_PERM;
				break;
			}

			// At this point, we should be up multi-user and successfully loaded the consoles into memory,
			// so now we actually spawn them and move to the normal state
			spawnConsoles();
			state = STATE_NORMAL;
			break;
		} case STATE_NORMAL: {
			// This is where init spends most of its time, reap processes, check signal vars
			sigprocmask(SIG_BLOCK, &blockMask, NULL);

			// This puts init into a blocking state until a caught signal changes either of the sigatomic vars
			while (reaped == ACTION_NORMAL && stopsys_condition == ACTION_NORMAL && alarmTriggered == ACTION_NORMAL)
				sigsuspend(&waitMask);

			// SIGALRM, handle a failed getty fork
			if (alarmTriggered == ACTION_ALARM) {
				alarmTriggered = ACTION_NORMAL;
				retryConsoles();
			}

			// SIGCHLD, reap a dead process
			if (reaped == ACTION_REAP) {
				reaped = ACTION_NORMAL;
				pid_t reapPID;
				while ((reapPID = waitpid(-1, NULL, WNOHANG)) > 0)
					// If the dead process is a console from rc.consoles, handle it
					consoleExit(reapPID);
			}

			// SIG(INT|USR1|USR2), stop the system
			if (stopsys_condition != ACTION_NORMAL)
				state = STATE_CKILL;
			break;
		} case STATE_CKILL: {
			// Send SIGHUP to every console
			broadcast("Sending SIGHUP to active consoles\n");
			for (int i = 0; i < nConsoles; i++) {
				if (consoles[i].pid > 1) {
					if (kill(-consoles[i].pid, SIGHUP) < 0) kill(consoles[i].pid, SIGHUP);
				}
			}
			state = STATE_STOPSYS;
			break;
		} case STATE_STOPSYS: {
			// Powerdown state, get the system ready for a poweroff/reboot/halt
			alarm(0);
			const char *stopType = "";
			openlog("init", LOG_PID | LOG_CONS, LOG_DAEMON);
			if (stopsys_condition == ACTION_REBOOT) {
				broadcast("Now rebooting system\n");
				syslog(LOG_ALERT, "ALERT! System going down for reboot.");
				stopType = "reboot";
			} else if (stopsys_condition == ACTION_HALT) {
				broadcast("Now halting system\n");
				syslog(LOG_ALERT, "ALERT! System going down for halt.");
				stopType = "halt";
			} else if (stopsys_condition == ACTION_POWEROFF) {
				broadcast("Now shutting down system\n");
				syslog(LOG_ALERT, "ALERT! System going down for poweroff.");
				stopType = "poweroff";
			}
			closelog();
			// Run /etc/rc.shutdown using the system /bin/sh
			stopServices(stopType);
			// Empty all of the signals so the re-exec'd init has a sane signal state
			sigprocmask(SIG_SETMASK, &waitMask, NULL);
			// This is needed to clear any random open FDs or references to things that would stop / from remounting RO
			// (again, had to learn that the hard way...)
			alarm(0);
			execl(argv[0], argv[0], "stopsys", stopType, NULL);

			// This shouldn't be reached, but we set these anyway to make sure things don't break
			state = STATE_REEXEC;
			break;
		} case STATE_REEXEC: {
			// The re-exec boundary, run stage2stopsys and call reboot(2)
			int err = stage2stopsys();
			if (err != 0) { // we handle the error here so we have access to argv
				broadcast("ERROR: Forking for %s failed: %s\n", S2_STOPSYS, strerror(err));
				broadcast("Falling back to emergency measures, system will %s in at least 2 seconds\n", argv[2]);
				sync();
				ksleep(1);
				sync();
				ksleep(1);
#ifdef __linux__ // BSDs don't require / to be remounted read-only (and remember, this is emergency code)
				if (mount(NULL, "/", NULL, MS_REMOUNT | MS_RDONLY, NULL) != 0) {
					err = errno;
					broadcast("Remounting / as read-only failed: %s\n", strerror(err));
				}
				sync();
				ksleep(1);
#endif
			}

			// Actually execute the reboot syscall with the given stopsys condition
			kstop(stopsys_condition);
			// kstop never returns, so this will never be reached, but humor is good
			broadcast("FATAL: You somehow caused a function that physically can't return to return.\n");
			broadcast("Init will exit in 5 seconds, and the kernel will panic. :/\n");
			ksleep(5);
			return 1;
		}}
	}
}
