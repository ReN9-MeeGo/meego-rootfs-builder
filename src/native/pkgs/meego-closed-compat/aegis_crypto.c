/* libaegis_crypto: the two helpers that the certificates page uses */
#include <stdlib.h>

char *base64_encode(const void *data, size_t len)
{
    static const char digits[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    const unsigned char *in = data;
    char *result = malloc((len + 2) / 3 * 4 + 1), *out = result;
    size_t i;

    if (!result)
        return NULL;
    for (i = 0; i < len; i += 3) {
        unsigned bits = in[i] << 16 | (i + 1 < len ? in[i + 1] << 8 : 0) | (i + 2 < len ? in[i + 2] : 0);
        *out++ = digits[bits >> 18];
        *out++ = digits[bits >> 12 & 63];
        *out++ = i + 1 < len ? digits[bits >> 6 & 63] : '=';
        *out++ = i + 2 < len ? digits[bits & 63] : '=';
    }
    *out = 0;
    return result;
}

void aegis_crypto_free(void *data)
{
    free(data);
}
