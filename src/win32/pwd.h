/* pwd.h - no password file on Windows; Umoria only reads the name. */
#ifndef PWD_H
#define PWD_H
struct passwd { char *pw_name; char *pw_dir; int pw_uid; };
#define getpwuid(u) ((struct passwd *)0)
#define getpwnam(n) ((struct passwd *)0)
#endif
