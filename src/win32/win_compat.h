/*
 * win_compat.h - included before every file in the Windows build.
 * Umoria 5.6 expects a Unix: these fill the gaps. GPL-3.0-or-later.
 */
#ifndef WIN_COMPAT_H
#define WIN_COMPAT_H
#include <signal.h>
/* signals Windows doesn't have: Umoria only installs handlers for them */
#ifndef SIGHUP
#define SIGHUP	1
#endif
#ifndef SIGQUIT
#define SIGQUIT	3
#endif
#ifndef SIGTRAP
#define SIGTRAP	5
#endif
#ifndef SIGIOT
#define SIGIOT	6
#endif
#ifndef SIGKILL
#define SIGKILL	9
#endif
#ifndef SIGBUS
#define SIGBUS	10
#endif
#ifndef SIGSYS
#define SIGSYS	12
#endif
#ifndef SIGPIPE
#define SIGPIPE	13
#endif
/* BSD file positioning and locking: one player per machine, so the
 * score-file lock always succeeds (see sys.c) */
#define L_SET	0
#define L_INCR	1
#define L_XTND	2
#define LOCK_SH	1
#define LOCK_EX	2
#define LOCK_NB	4
#define LOCK_UN	8
int flock(int fd, int op);

/* no users or process signals: stand-ins in sys.c */
#include <string.h>
#include <process.h>
#endif
