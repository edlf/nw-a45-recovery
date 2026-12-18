#ifndef LOG_H
#define LOG_H

// Everything goes to stdout (the console) and to LOG_FILE.
#define LOG_FILE "/tmp/zees_recovery.log"

void log_open(void);
void logf_(const char *fmt, ...) __attribute__((format(printf, 1, 2)));
#define LOG(...) logf_(__VA_ARGS__)

#endif /* LOG_H */
