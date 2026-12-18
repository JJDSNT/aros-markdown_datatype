/* Optional host-only oracle attribution. No application code links MD4C's
 * HTML renderer. Output is compared in memory by tests, never displayed. */
#include "md4c-html.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static void write_html(const MD_CHAR *s, MD_SIZE n, void *unused)
{
    (void)unused;
    if (n && fwrite(s,1,n,stdout)!=n) exit(2);
}
int main(int argc, char **argv)
{
    const size_t cap=4u*1024u*1024u;
    unsigned char *bytes;
    size_t length;
    unsigned flags=0;
    int rc;
    if (argc==2 && !strcmp(argv[1],"--gfm"))
        flags=MD_FLAG_TABLES|MD_FLAG_STRIKETHROUGH|MD_FLAG_TASKLISTS|MD_FLAG_PERMISSIVEAUTOLINKS;
    else if(argc!=1) return 2;
    bytes=malloc(cap+1);
    if(!bytes) return 2;
    length=fread(bytes,1,cap+1,stdin);
    if(ferror(stdin) || length>cap) { free(bytes); return 2; }
    rc=md_html((const char *)bytes,(MD_SIZE)length,write_html,NULL,flags,MD_HTML_FLAG_SKIP_UTF8_BOM);
    free(bytes);
    return rc || ferror(stdout)?1:0;
}
