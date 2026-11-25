/*
 * LD_PRELOAD shim for mcompositor (GL mode): give its effect shader programs
 * a projection matrix.
 *
 * MGLResourceManager::initVertices() sets the vertex shader's "matProj"
 * uniform only on the built-in programs (normal and blur). Programs that
 * installPixelShader() builds later for MCompositeWindowShaderEffect (the
 * dim effect the swipe extension puts on the desktop, the window cropper)
 * keep the GLSL default, an all-zero matrix, so everything they draw
 * collapses to nothing: launch, minimise and swipe animations show black
 * instead of the desktop and the window.
 *
 * Fix: when a program with a "matProj" uniform is made current and has not
 * been given one for the current viewport size, set the same orthographic
 * projection initVertices() uses. Doing it in glUseProgram() also covers
 * programs that Qt's MeeGo shader cache restores with glProgramBinaryOES
 * instead of linking. Setting it on the built-in programs too is harmless:
 * the value is identical.
 *
 * Build: cc -shared -fPIC -O2 -o libmcompositormatproj.so mcompositor_matproj.c -ldl
 *        (needs GLES2 headers; links against nothing GL, symbols resolve in
 *        mcompositor's libGLESv2)
 */
#define _GNU_SOURCE
#include <dlfcn.h>
#include <GLES2/gl2.h>

#define MAX_PROGRAMS 256

static struct {
    GLuint prog;
    GLint w, h;  /* viewport size matProj was set for; 0 = never */
} done[MAX_PROGRAMS];

static void set_projection(GLuint prog)
{
    GLint vp[4] = {0, 0, 0, 0};
    GLint loc;
    int i, slot = -1;

    glGetIntegerv(GL_VIEWPORT, vp);
    if (vp[2] <= 0 || vp[3] <= 0)
        return;

    for (i = 0; i < MAX_PROGRAMS; i++) {
        if (done[i].prog == prog) {
            if (done[i].w == vp[2] && done[i].h == vp[3])
                return;
            slot = i;
            break;
        }
        if (slot < 0 && done[i].prog == 0)
            slot = i;
    }
    if (slot < 0)
        return;

    loc = glGetUniformLocation(prog, "matProj");
    done[slot].prog = prog;
    done[slot].w = vp[2];
    done[slot].h = vp[3];
    if (loc < 0)
        return;

    {
        /* Column-major; same values as initVertices()' projMatrix. */
        const GLfloat m[16] = {
            2.0f / vp[2], 0.0f,          0.0f, 0.0f,
            0.0f,         -2.0f / vp[3], 0.0f, 0.0f,
            0.0f,         0.0f,          -1.0f, 0.0f,
            -1.0f,        1.0f,          0.0f, 1.0f,
        };
        glUniformMatrix4fv(loc, 1, GL_FALSE, m);
    }
}

void glUseProgram(GLuint prog)
{
    static void (*real)(GLuint);

    if (!real)
        real = (void (*)(GLuint))dlsym(RTLD_NEXT, "glUseProgram");
    real(prog);
    if (prog)
        set_projection(prog);
}

/* A deleted program's name can be reused for a new one. */
void glDeleteProgram(GLuint prog)
{
    static void (*real)(GLuint);
    int i;

    if (!real)
        real = (void (*)(GLuint))dlsym(RTLD_NEXT, "glDeleteProgram");
    for (i = 0; i < MAX_PROGRAMS; i++)
        if (done[i].prog == prog)
            done[i].prog = 0, done[i].w = done[i].h = 0;
    real(prog);
}

/* Relinking resets uniforms. */
void glLinkProgram(GLuint prog)
{
    static void (*real)(GLuint);
    int i;

    if (!real)
        real = (void (*)(GLuint))dlsym(RTLD_NEXT, "glLinkProgram");
    real(prog);
    for (i = 0; i < MAX_PROGRAMS; i++)
        if (done[i].prog == prog)
            done[i].w = done[i].h = 0;
}
