/*
 * Aegis credential stub - LD_PRELOAD library that makes applauncherd's
 * security check pass on a kernel with no Aegis.
 *
 * Problem: libapplauncherd checks the invoker's credentials with
 *          creds_getpeer() + creds_str2creds() + creds_have_p(). Harmattan
 *          stored those tokens in Aegis; a mainline kernel has none, so
 *          creds_have_p() always says no and the daemon answers
 *          "Connection: invoker doesn't have enough credentials to call
 *          launcher" -- invoker then dies with "Security credential check
 *          failed". Apps whose Exec is a plain ELF still start because invoker
 *          falls back to exec'ing them, but .launch files (Settings, i.e.
 *          duicontrolpanel.launch) can only be run by applauncherd, so they
 *          never open.
 *
 * Solution: answer yes to creds_have_p() and success to creds_confine2().
 *           There is nothing to enforce here -- MeeGo is the only thing on the
 *           device and it already runs as root.
 *
 * Build:   gcc -shared -fPIC -O2 -o libcredsstub.so creds_stub.c
 * Usage:   LD_PRELOAD=/usr/lib/libcredsstub.so applauncherd
 */

/* Real signatures from libcreds sys/creds.h; the argument values are ignored,
 * so the exact typedefs do not matter, only that the ABI matches (all of these
 * are word-sized on armhf). */

int creds_have_p(void *creds, unsigned int type, unsigned int value)
{
    (void)creds; (void)type; (void)value;
    return 1;
}

int creds_confine2(int pid, int flags, void *creds)
{
    (void)pid; (void)flags; (void)creds;
    return 0;
}
