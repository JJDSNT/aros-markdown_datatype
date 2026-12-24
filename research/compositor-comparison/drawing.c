/* What the calls cost that text.datatype makes for each run of text, in a
 * window of this system: where the time of scrolling text goes.
 * Run in a guest by class.sh. */
#include <stdio.h>
#include <string.h>
#include <sys/time.h>
#include <proto/exec.h>
#include <proto/graphics.h>
#include <proto/intuition.h>
#include <graphics/rpattr.h>

static double seconds(void) { struct timeval t; gettimeofday(&t, NULL); return t.tv_sec + t.tv_usec * 1e-6; }
#define TIME(name, n, code) do { int i; double t = seconds(); \
    for (i = 0; i < (n); ++i) { code; } \
    WaitBlit(); printf("drawing %-28s %7.1f us\n", name, (seconds() - t) * 1e6 / (n)); } while (0)

int main(void)
{
    static const char line[] = "The quick brown fox jumps over the lazy dog and runs away from it again";
    struct Window *w = OpenWindowTags(NULL, WA_PubScreenName, (IPTR)"DTVIEW", WA_PubScreenFallBack, TRUE, WA_Width, 620, WA_Height, 480, WA_Activate, TRUE, TAG_DONE);
    struct RastPort *rp;
    int length = sizeof(line) - 1;
    if (!w) return 20;
    rp = w->RPort;
    printf("drawing font %s %d flags=%x style=%x\n", rp->Font->tf_Message.mn_Node.ln_Name, rp->Font->tf_YSize,
           rp->Font->tf_Flags, rp->Font->tf_Style);
    SetABPenDrMd(rp, 1, 0, JAM2);
    TIME("Text, 71 characters", 2000, Move(rp, 10, 20 + i % 25 * 16); Text(rp, (STRPTR)line, length));
    TIME("Text, 5 characters", 2000, Move(rp, 10, 20 + i % 25 * 16); Text(rp, (STRPTR)line, 5));
    SetSoftStyle(rp, FSF_BOLD, AskSoftStyle(rp));
    TIME("Text, 71 characters, bold", 2000, Move(rp, 10, 20 + i % 25 * 16); Text(rp, (STRPTR)line, length));
    SetSoftStyle(rp, FS_NORMAL, AskSoftStyle(rp));
    SetABPenDrMd(rp, 1, 0, JAM1);
    TIME("Text, 71 characters, JAM1", 2000, Move(rp, 10, 20 + i % 25 * 16); Text(rp, (STRPTR)line, length));
    TIME("RectFill, 600x16", 2000, RectFill(rp, 10, 20 + i % 25 * 16, 609, 35 + i % 25 * 16));
    TIME("ScrollRaster, 600x400 by 16", 500, ScrollRaster(rp, 0, i & 1 ? 16 : -16, 10, 20, 609, 419));
    CloseWindow(w);
    return 0;
}
