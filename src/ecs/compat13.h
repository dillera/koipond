/* Kickstart 1.3 stand-ins for the V36 calls the shared code uses. */
#ifndef COMPAT13_H
#define COMPAT13_H

#include <exec/memory.h>
#include <proto/exec.h>
#include <clib/alib_protos.h>

static inline APTR AllocVec13(ULONG size, ULONG flags)
{
    ULONG *m = (ULONG *)AllocMem(size + 4, flags);
    if (!m)
        return 0;
    *m = size + 4;
    return m + 1;
}

static inline void FreeVec13(APTR p)
{
    if (p)
        FreeMem((ULONG *)p - 1, ((ULONG *)p)[-1]);
}

#define AllocVec(s, f) AllocVec13((s), (f))
#define FreeVec(p) FreeVec13(p)
#define CreateMsgPort() CreatePort(0, 0)
#define DeleteMsgPort(p) DeletePort(p)
#define CreateIORequest(port, size) ((APTR)CreateExtIO((port), (size)))
#define DeleteIORequest(io) DeleteExtIO((struct IORequest *)(io))

#endif
