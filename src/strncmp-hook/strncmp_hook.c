#define _GNU_SOURCE
#include <dlfcn.h>
#include <string.h>
#include <stdio.h>
#include <stdlib.h>

// Function pointer type for the original strncmp
typedef int (*orig_strncmp_type)(const char *, const char *, size_t);

// Our hook implementation of strncmp
int strncmp(const char *s1, const char *s2, size_t n) {
    // Get a handle to the original function
    orig_strncmp_type original_strncmp = (orig_strncmp_type)dlsym(RTLD_NEXT, "strncmp");

    // Get the expected touchscreen device name from environment variable
    const char *expected_name = getenv("TOUCHSCREEN_DEVICE_NAME");
    if (!expected_name) {
        expected_name = "MELFAS MMS114 Touchscreen";
    }

    // Special case: If comparing the expected touchscreen name with "Atmel",
    // lie about the match by returning 0 (strings are equal)
    if (s1 && s2 && strcmp(s1, expected_name) == 0 &&
        strcmp(s2, "Atmel") == 0) {
        fprintf(stderr, "MATCH FORCED! Returning 0 instead of actual comparison\n");
        return 0;
    }

    return original_strncmp(s1, s2, n);
}
