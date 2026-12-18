/* Verify the provider's Bidi_Class lookup, independently from UAX9
 * sequence tests. Unicode @missing defaults are ordered; explicit ranges
 * override them. Check every scalar, including currently unassigned ones. */
#include <SheenBidi.h>
#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define LIMIT 0x110000u
#define CHECK(x) do { if(!(x)) { fprintf(stderr,"%s:%d: %s\n",__FILE__,__LINE__,#x); exit(1); } } while(0)
#define BC(n) {#n,SBBidiType##n}
static const struct {const char *name; SBBidiType type;} classes[]={
    BC(L),BC(R),BC(AL),BC(EN),BC(ES),BC(ET),BC(AN),BC(CS),BC(NSM),BC(BN),
    BC(B),BC(S),BC(WS),BC(ON),BC(LRE),BC(LRO),BC(RLE),BC(RLO),BC(PDF),
    BC(LRI),BC(RLI),BC(FSI),BC(PDI),
    {"Left_To_Right",SBBidiTypeL},{"Right_To_Left",SBBidiTypeR},
    {"Arabic_Letter",SBBidiTypeAL},{"European_Terminator",SBBidiTypeET}
};
#undef BC

static SBBidiType lookup(const char *name)
{
    size_t i;
    for(i=0;i<sizeof(classes)/sizeof(*classes);i++)
        if(!strcmp(name,classes[i].name)) return classes[i].type;
    fprintf(stderr,"Unknown class: %s\n",name); exit(1);
}
static void load(const char *path,unsigned char *map,unsigned char *explicit_map)
{
    FILE *f=fopen(path,"r");
    char line[2048];
    unsigned missing=0,explicit_ranges=0;
    CHECK(f);
    memset(map,0,LIMIT);
    if(explicit_map) memset(explicit_map,0,LIMIT);
    while(fgets(line,sizeof(line),f)) {
        char *p=line,*end,*comment;
        unsigned long first,last;
        unsigned char type;
        int is_default=0;
        CHECK(strchr(line,'\n') || feof(f));
        while(isspace((unsigned char)*p)) p++;
        if(*p=='#') {
            p=strstr(p,"@missing:");
            if(!p) continue;
            CHECK(!explicit_ranges);
            p+=9; is_default=1; missing++;
        }
        comment=strchr(p,'#'); if(comment) *comment=0;
        while(isspace((unsigned char)*p)) p++;
        if(!*p) continue;
        first=strtoul(p,&end,16); CHECK(end!=p && first<LIMIT);
        p=end; last=first;
        if(p[0]=='.' && p[1]=='.') {
            p+=2; last=strtoul(p,&end,16); CHECK(end!=p && last>=first && last<LIMIT); p=end;
        }
        while(isspace((unsigned char)*p)) p++;
        CHECK(*p==';'); p++;
        while(isspace((unsigned char)*p)) p++;
        end=p; while(*end&&!isspace((unsigned char)*end)) end++; *end=0;
        type=(unsigned char)lookup(p);
        if(!is_default) {
            explicit_ranges++;
            if(explicit_map) memset(explicit_map+first,1,last-first+1);
        }
        memset(map+first,type,last-first+1);
    }
    CHECK(!ferror(f)); fclose(f);
    CHECK(missing && explicit_ranges);
    fprintf(stderr,"Loaded %s: %u default ranges, %u explicit ranges\n",path,missing,explicit_ranges);
}
static unsigned record(FILE *baseline,int report,unsigned start,unsigned end,
                       unsigned expected,unsigned actual)
{
    char row[80],saved[80];
    CHECK(snprintf(row,sizeof(row),"%06X..%06X %u %u\n",start,end,expected,actual)>0);
    if(report) fputs(row,stdout);
    if(baseline && (!fgets(saved,sizeof(saved),baseline) || strcmp(row,saved))) {
        fprintf(stderr,"Unexpected range: %s",row); return 1;
    }
    return 0;
}
int main(int argc,char **argv)
{
    unsigned char *expected=malloc(LIMIT),*explicit_map=malloc(LIMIT),*historical=NULL;
    unsigned cp,cases=0,failed=0,changed=0,explicit_failed=0,ranges=0,unexpected=0;
    unsigned start=0,end=0,e=0,a=0;
    FILE *baseline=NULL;
    int report=argc==3 && !strcmp(argv[2],"--report"),pending=0;
    CHECK(expected && explicit_map && argc>=2 && argc<=4);
    load(argv[1],expected,explicit_map);
    if(argc==4) { CHECK(!strcmp(argv[2],"--known")); baseline=fopen(argv[3],"r"); CHECK(baseline); }
    else if(argc==3 && !report) {
        historical=malloc(LIMIT); CHECK(historical); load(argv[2],historical,NULL);
    }
    for(cp=0;cp<LIMIT;cp++) {
        unsigned actual;
        CHECK(expected[cp]!=0 && (!historical || historical[cp]!=0));
        if(cp>=0xd800 && cp<=0xdfff) continue; /* not Unicode scalars */
        actual=SBCodepointGetBidiType((SBCodepoint)cp); cases++;
        if(actual!=expected[cp]) {
            failed++; explicit_failed+=explicit_map[cp];
            if(pending && cp==end+1 && e==expected[cp] && a==actual) end=cp;
            else {
                if(pending) { unexpected+=record(baseline,report,start,end,e,a); ranges++; }
                start=end=cp; e=expected[cp]; a=actual; pending=1;
            }
        }
        if(historical && historical[cp]!=expected[cp]) changed++;
    }
    if(pending) { unexpected+=record(baseline,report,start,end,e,a); ranges++; }
    if(baseline) {
        char row[80]; if(fgets(row,sizeof(row),baseline)) { fprintf(stderr,"Missing expected range: %s",row); unexpected++; }
        CHECK(!ferror(baseline)); fclose(baseline);
    }
    fprintf(stderr,"Bidi_Class: %u/%u scalars match (%u differences in %u ranges, %u explicit)\n",
            cases-failed,cases,failed,ranges,explicit_failed);
    if(historical) fprintf(stderr,"Unicode version delta: %u scalar values have changed Bidi_Class\n",changed);
    if(argc==4) CHECK(failed==2469u && explicit_failed==0u);
    if(historical) CHECK(changed==916u);
    free(historical); free(explicit_map); free(expected);
    return cases!=1112064u || unexpected || (argc!=4 && !report && failed);
}
