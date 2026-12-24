// Prints whether a window is redirected: only then does it have a named pixmap.
#include <X11/Xlib.h>
#include <X11/extensions/Xcomposite.h>
#include <stdio.h>
#include <stdlib.h>
static int failed;
static int onError(Display *d, XErrorEvent *e) { (void)d; (void)e; failed = 1; return 0; }
int main(int argc, char **argv)
{
    Display *d = XOpenDisplay(0);
    if (!d || argc < 2) return 2;
    XSetErrorHandler(onError);
    XCompositeNameWindowPixmap(d, strtoul(argv[1], 0, 0));
    XSync(d, False);
    puts(failed ? "NOT redirected" : "redirected (composited)");
    return failed;
}
