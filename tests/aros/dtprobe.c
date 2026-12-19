/* AROS guest test: report how datatypes.library classifies files.
 * usage: dtprobe LISTFILE [OPEN]   (one path per line)
 * Output per path: path<TAB>name<TAB>basename<TAB>group<TAB>id
 * With OPEN, also try NewDTObject and append ok or the error code. */
#include <stdio.h>
#include <string.h>
#include <proto/exec.h>
#include <proto/dos.h>
#include <proto/datatypes.h>
#include <datatypes/datatypes.h>
#include <datatypes/datatypesclass.h>

struct Library *DataTypesBase;

static void print_id(ULONG id)
{
    int shift;
    putchar('\t');
    for (shift = 24; shift >= 0; shift -= 8) {
        int c = (int)((id >> shift) & 0xff);
        putchar(c >= 32 && c < 127 ? c : '.');
    }
}

int main(int argc, char **argv)
{
    char path[256];
    FILE *list;
    int open_objects = argc > 2 && !strcmp(argv[2], "OPEN");

    if (argc < 2 || !(list = fopen(argv[1], "r"))) return 20;
    DataTypesBase = OpenLibrary("datatypes.library", 39);
    if (!DataTypesBase) { fclose(list); return 20; }
    while (fgets(path, sizeof(path), list)) {
        BPTR lock;
        struct DataType *dt;
        path[strcspn(path, "\r\n")] = 0;
        if (!*path) continue;
        printf("%s", path);
        lock = Lock(path, SHARED_LOCK);
        dt = lock ? ObtainDataTypeA(DTST_FILE, (APTR)lock, NULL) : NULL;
        if (dt) {
            struct DataTypeHeader *h = dt->dtn_Header;
            printf("\t%s\t%s", h->dth_Name, h->dth_BaseName);
            print_id(h->dth_GroupID);
            print_id(h->dth_ID);
            ReleaseDataType(dt);
        } else printf("\tNONE\t-\t-\t-");
        if (lock) UnLock(lock);
        if (open_objects) {
            Object *o = NewDTObjectA(path, NULL);
            if (o) { printf("\tok"); DisposeDTObject(o); }
            else printf("\terror %ld", (long)IoErr());
        }
        putchar('\n');
        fflush(stdout);
    }
    fclose(list);
    CloseLibrary(DataTypesBase);
    return 0;
}
