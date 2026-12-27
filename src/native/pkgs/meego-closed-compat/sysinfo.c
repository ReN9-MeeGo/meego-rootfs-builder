/* libsysinfo: reads the values from a text file with lines like "/component/product=RM-696". */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifndef SYSINFO_VALUES
#define SYSINFO_VALUES "/var/cache/sysinfod/values"
#endif

struct system_config { int unused; };

/* A missing file is not an error here, every key is then absent. */
int sysinfo_init(struct system_config **config)
{
    *config = calloc(1, sizeof(**config));
    return *config ? 0 : -1;
}

void sysinfo_finish(struct system_config *config)
{
    free(config);
}

/* The caller frees the data. */
int sysinfo_get_value(struct system_config *config, const char *key, uint8_t **data, unsigned long *size)
{
    FILE *f;
    char *line = NULL;
    size_t room = 0, keylen = key ? strlen(key) : 0;
    ssize_t len;
    int result = -1;

    *data = NULL;
    *size = 0;
    if (!config || !keylen || !(f = fopen(SYSINFO_VALUES, "re")))
        return -1;
    while (result && (len = getline(&line, &room, f)) > 0) {
        if (line[len - 1] == '\n')
            line[--len] = 0;
        if ((size_t)len <= keylen || line[keylen] != '=' || memcmp(line, key, keylen))
            continue;
        if (!(*data = (uint8_t *)strdup(line + keylen + 1)))
            break;
        *size = len - keylen - 1;
        result = 0;
    }
    free(line);
    fclose(f);
    return result;
}
