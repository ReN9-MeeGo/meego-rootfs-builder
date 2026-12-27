/* libcreds: there is no Aegis, so there are no credentials to drop. */
long creds_confine(const char *path)
{
    (void)path;
    return 0;
}
