/* net.h - downloads through the device's own wget (same as KinAMP does).
 * A Job runs wget in a child process so the GTK screen stays responsive. */
#ifndef ARABICLIB_NET_H
#define ARABICLIB_NET_H
#include <sys/types.h>

typedef struct {
    pid_t pid;
    char url[1600];
    char out[1100];
    char referer[600];
    int  tier;                /* 0 full options, 1 without Referer, 2 bare wget */
    int  status;              /* 0 running, 1 finished ok, -1 failed, -2 cancelled */
} Job;

/* Starts the download of url into file `out` (overwritten). Returns 0 or -1. */
int  job_start(Job *j, const char *url, const char *out, const char *referer);
/* Call regularly: returns j->status (on failure retries with fewer wget options:
 * first without Referer, then a bare `wget -O`, for wget builds that lack them). */
int  job_poll(Job *j);
void job_cancel(Job *j);
long file_size(const char *path);
/* Reads a whole (small) file into a malloc'ed, NUL-terminated string. */
char *read_file(const char *path, size_t max);
/* Name of the wget binary: $ARABICLIB_WGET or "wget". */
const char *net_wget(void);

#endif
