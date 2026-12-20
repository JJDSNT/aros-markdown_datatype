/* save FILE NAME: what a DataType makes of a file, after a layout in a window.
 * Prints the class and whether it made an object, saves SYS:out/NAME.iff and
 * NAME.raw, and copies to the clipboard. */
#include <stdio.h>

#include <clib/alib_protos.h>
#include <datatypes/datatypesclass.h>
#include <dos/dos.h>
#include <intuition/gadgetclass.h>

#include <proto/datatypes.h>
#include <proto/dos.h>
#include <proto/exec.h>
#include <proto/intuition.h>

int main(int argc, char **argv)
{
    struct Window *window = OpenWindowTags(NULL, WA_Left, 10, WA_Top, 20, WA_Width, 600, WA_Height, 400,
                                           WA_IDCMP, 0, TAG_DONE);
    Object *object = argc > 2 ? NewDTObject((APTR)argv[1], TAG_DONE) : NULL;
    const char *name = argc > 2 ? argv[2] : "usage";
    struct DTSpecialInfo *info;
    struct DataType *type = NULL;
    struct dtGeneral copy;
    int i, raw;

    if (!window || !object) {
        printf("%s: no object, error %ld\n", name, (long)IoErr());
        if (window) CloseWindow(window);
        return RETURN_ERROR;
    }
    GetDTAttrs(object, DTA_DataType, (IPTR)&type, TAG_DONE);
    printf("%s: %s\n", name, type ? (const char *)type->dtn_Header->dth_BaseName : "?");
    SetAttrs(object, GA_Left, 10, GA_Top, 20, GA_Width, 560, GA_Height, 350, TAG_DONE);
    info = (struct DTSpecialInfo *)((struct Gadget *)object)->SpecialInfo;
    AddDTObject(window, NULL, object, -1);
    RefreshDTObjects(object, window, NULL, TAG_DONE);
    Delay(25); /* the layout starts on a process of its own */
    for (i = 0; i < 500 && (info->si_Flags & DTSIF_LAYOUT); ++i) Delay(2);

    for (raw = 0; raw < 2; ++raw) {
        struct dtWrite save;
        char path[128];
        snprintf(path, sizeof(path), "SYS:out/%s.%s", name, raw ? "raw" : "iff");
        save.MethodID = DTM_WRITE; save.dtw_GInfo = NULL; save.dtw_AttrList = NULL;
        save.dtw_Mode = raw ? DTWM_RAW : DTWM_IFF;
        if (!(save.dtw_FileHandle = Open(path, MODE_NEWFILE))) return RETURN_ERROR;
        DoMethodA(object, (Msg)&save);
        Close(save.dtw_FileHandle);
    }
    copy.MethodID = DTM_COPY; copy.dtg_GInfo = NULL;
    DoMethodA(object, (Msg)&copy);

    RemoveDTObject(window, object);
    DisposeDTObject(object);
    CloseWindow(window);
    return RETURN_OK;
}
