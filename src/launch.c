/* The AGA version's first code, built for the 68000 (as is the libnix
 * it links with) so that any Amiga gets this far. Without Kickstart 3, a
 * 68020 and AGA (Lisa's ID is $F8) it starts the OCS/ECS version from
 * beside it instead, so either icon works on any Amiga. */
#include <exec/execbase.h>
#include <dos/dos.h>
#include <dos/dostags.h>
#include <proto/exec.h>
#include <proto/dos.h>

extern struct ExecBase *SysBase;
int koi_main(int argc, char **argv);    /* main.c, 68020 code */

/* Start KoiPondECS on its own and leave at once: an A500+ or A600 has
 * no room for both of us. Kickstart 2 is needed, as libnix's startup
 * here already needs it. The command line is built a byte at a time
 * (gcc copies short strings a word at a time, which a 68000 can't do at
 * an odd address) in a static buffer (gcc 6.5 indexed a local one 12
 * bytes off). */
static int run_ecs(int argc, char **argv)
{
    static char cmd[96];
    const char *s;
    BPTR in, out, old;
    int i, n = 0;
    LONG rc;
    for (s = "KoiPondECS"; *s; )
        cmd[n++] = *s++;
    for (i = 1; i < argc; i++) {
        cmd[n++] = ' ';
        for (s = argv[i]; *s && n < (int)sizeof cmd - 1; )
            cmd[n++] = *s++;
    }
    cmd[n] = 0;
    /* found beside us; its messages, if any, in our shell's console or,
     * from Workbench, in a window that opens only if there are some */
    old = CurrentDir(GetProgramDir());
    in = Open((STRPTR)"NIL:", MODE_OLDFILE);
    out = argc ? Open((STRPTR)"*", MODE_NEWFILE) : 0;
    if (!out)
        out = Open((STRPTR)"CON:0/20/640/80/Koi Pond/AUTO/CLOSE/WAIT", MODE_NEWFILE);
    rc = in && out ? SystemTags((STRPTR)cmd, SYS_Input, in, SYS_Output, out, SYS_Asynch, TRUE,
                                NP_StackSize, 8192, TAG_END)
                   : -1;
    if (rc == -1) {
        /* not started: the handles are still ours */
        if (in)
            Close(in);
        if (out)
            Close(out);
    }
    CurrentDir(old);
    return rc == -1 ? 20 : 0;
}

int main(int argc, char **argv)
{
    if (SysBase->LibNode.lib_Version >= 39 && (SysBase->AttnFlags & AFF_68020) &&
        (*(volatile UWORD *)0xdff07c & 0xff) == 0xf8)
        return koi_main(argc, argv);
    return run_ecs(argc, argv);
}
