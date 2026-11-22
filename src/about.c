/* The info panel (I): who made it, the Kickstart and Workbench it is
 * running on, and the version and commit this build was made from. */
#include <stdio.h>
#include <exec/execbase.h>
#include <dos/dosextens.h>
#include <proto/exec.h>
#include "koi.h"

extern struct ExecBase *SysBase;
extern const char koi_build[];          /* build/gen/build.c, from git */

/* for the Shell's Version command */
static const char verstag[] __attribute__((used)) =
#ifdef KOI_ECS
    "$VER: KoiPondECS " KOI_VERSION " (" KOI_DATE ")";
#else
    "$VER: KoiPond " KOI_VERSION " (" KOI_DATE ")";
#endif

/* the release a version number stands for, as people know it */
static const char *release(UWORD v, UWORD r)
{
    static const char *names[] = { "1.2", "1.3", NULL, "2.0", NULL, "2.1", "3.0", "3.1" };
    if (v == 37)
        return r >= 299 ? "2.05" : "2.04";      /* Kickstart 37.299+ came with the A600 */
    if (v >= 33 && v <= 40)
        return names[v - 33];
    return v == 46 ? "3.1.4" : v == 47 ? "3.2" : NULL;
}

static void version_line(char *s, const char *what, UWORD v, UWORD r)
{
    const char *rel = release(v, r);
    if (rel)
        sprintf(s, "%s %u.%u (%s)", what, v, r, rel);
    else
        sprintf(s, "%s %u.%u", what, v, r);
}

void about_lines(char line[ABOUT_LINES][40])
{
    struct Process *me = (struct Process *)FindTask(NULL);
    struct Library *vl;
    APTR win = me->pr_WindowPtr;
    /* the ROM ends with its size, and starts with a magic word and its
     * version (Kickstart 1.3 leaves SysBase->SoftVer at 0) */
    ULONG size = *(volatile ULONG *)0xffffec;
    volatile UWORD *rom = (volatile UWORD *)(0x1000000 - size);

    sprintf(line[0], "Koi Pond Amiga by Diller 2026 GPL3");
    if ((size == 0x40000 || size == 0x80000) && (rom[0] & 0xfff8) == 0x1110)
        version_line(line[1], "Kickstart ROM", rom[6], rom[7]);
    else
        version_line(line[1], "Kickstart", SysBase->LibNode.lib_Version, SysBase->SoftVer);
    /* Workbench's version is version.library's, on the Workbench disk; no
     * "insert volume" requester if this was booted from another */
    me->pr_WindowPtr = (APTR)-1;
    vl = OpenLibrary((STRPTR)"version.library", 0);
    me->pr_WindowPtr = win;
    if (vl) {
        version_line(line[2], "Workbench", vl->lib_Version, vl->lib_Revision);
        CloseLibrary(vl);
    } else {
        sprintf(line[2], "No Workbench loaded");
    }
    sprintf(line[3], "Version %s, build %.20s", KOI_VERSION, koi_build);
}
