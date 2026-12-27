/* libaegis_certman without a certificate store: a domain never opens, only the conversion of key ids is real. */
#include <errno.h>
#include <stdio.h>
#include <string.h>

#define KEY_ID_LEN 20

int aegis_certman_open_domain(const char *name, int flags, void **handle)
{
    (void)flags;
    fprintf(stderr, "libaegis_certman: no certificate store, cannot open %s\n", name ? name : "(null)");
    if (handle)
        *handle = NULL;
    return ENOENT;
}

int aegis_certman_iterate_certs(void *domain, int cb(int, void *, void *), void *ctx)
{
    (void)domain; (void)cb; (void)ctx;
    return 0;
}

int aegis_certman_close_domain(void *domain)
{
    (void)domain;
    return 0;
}

int aegis_certman_get_key_id(void *cert, unsigned char *id)
{
    (void)cert;
    memset(id, 0, KEY_ID_LEN);
    return ENOENT;
}

int aegis_certman_get_nickname(void *cert, char *to, unsigned size)
{
    (void)cert;
    if (to && size)
        *to = 0;
    return ENOENT;
}

int aegis_certman_store_key(unsigned char *id, void *key, char *password)
{
    (void)id; (void)key; (void)password;
    return ENOENT;
}

int aegis_certman_retrieve_key(unsigned char *id, void **key, char *password)
{
    (void)id; (void)password;
    if (key)
        *key = NULL;
    return ENOENT;
}

int aegis_certman_key_id_to_str(unsigned char *id, char *to, unsigned size)
{
    int i;

    if (size < 2 * KEY_ID_LEN + 1)
        return EINVAL;
    for (i = 0; i < KEY_ID_LEN; i++)
        sprintf(to + 2 * i, "%02x", id[i]);
    return 0;
}

/* Twenty bytes in hex, with or without colons between them. */
int aegis_certman_str_to_key_id(char *from, unsigned char *id)
{
    int i;

    if (!from)
        return 0;
    for (i = 0; i < KEY_ID_LEN; i++) {
        unsigned byte;
        int used = 0;
        if (sscanf(from, "%2x%n", &byte, &used) != 1 || used != 2)
            return EINVAL;
        id[i] = byte;
        from += 2;
        if (*from == ':')
            from++;
    }
    return *from ? EINVAL : 0;
}
