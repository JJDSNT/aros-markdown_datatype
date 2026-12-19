/* Test the raw line-break provider separately from AMDT's grapheme-safe
 * profile. Corpus markers specify opportunities, not mandatory vs soft. */
#include "amdt_unicode.h"
#include "linebreak.h"
#include "graphemebreak.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CHECK(x) do { if(!(x)) { fprintf(stderr,"%s:%d: %s\n",__FILE__,__LINE__,#x); exit(1); } } while(0)
#define CAP 4096u

static size_t encode(uint32_t cp,char *out)
{
    CHECK(cp<=0x10ffff && !(cp>=0xd800 && cp<=0xdfff));
    if(cp<0x80) { out[0]=(char)cp; return 1; }
    if(cp<0x800) { out[0]=(char)(0xc0|(cp>>6)); out[1]=(char)(0x80|(cp&63)); return 2; }
    if(cp<0x10000) {
        out[0]=(char)(0xe0|(cp>>12)); out[1]=(char)(0x80|((cp>>6)&63)); out[2]=(char)(0x80|(cp&63)); return 3;
    }
    out[0]=(char)(0xf0|(cp>>18)); out[1]=(char)(0x80|((cp>>12)&63));
    out[2]=(char)(0x80|((cp>>6)&63)); out[3]=(char)(0x80|(cp&63)); return 4;
}

static int allowed(unsigned char raw)
{
    return raw==LINEBREAK_MUSTBREAK || raw==LINEBREAK_ALLOWBREAK;
}

/* The adapter sees plain Latin words itself and gives the provider only the
 * rest, in pieces. Random text must come out as from the provider alone. */
static void pieces(void)
{
    static const uint32_t signs[]={'.',',',':',';','!','?','-','/','(',')','[',']','{','}','"','\'','%','$','+','=','*','&',
        '#','@','_','~','|','<','>','\\','^','`','\t','\n',0xa0,0xab,0xbb,0xad,0xb0,0xb4,0xd7,0xf7,0xaa,0xba,0xa7,0x2013,0x2014,
        0x2018,0x2019,0x201c,0x201d,0x2026,0x2028,0x200b,0x200d,0x301,0x5d0,0x627,0x661,0x3b1,0x430,0xe01,0x4e00,0x3001,0x3041,
        0xac00,0x1f468,0x1f1e6,0xfe0f,0x20ac,0x2212,0x2190,0x0178,0x0149,0x1c4};
    uint32_t seed=1,round,i,differ=0;
    for(round=0;round<400000;round++) {
        char text[160],raw[160],graph[160];
        unsigned char flags[160];
        size_t n=0,k;
        uint32_t count=1+round%30;
        for(i=0;i<count;i++) {
            uint32_t r=(seed=seed*1664525u+1013904223u)>>16,cp;
            switch(r%8) {
            case 0: case 1: cp=' '; break;
            case 2: cp=signs[(r>>3)%(sizeof(signs)/sizeof(signs[0]))]; break;
            case 3: cp=0xc0+(r>>3)%0xc0; break;
            case 4: cp='0'+(r>>3)%10; break;
            case 5: cp=round&1?'A'+(r>>3)%26:(uint32_t)".,:;"[(r>>3)%4]; break;
            default: cp='a'+(r>>3)%26; break;
            }
            n+=encode(cp,text+n);
        }
        set_linebreaks_utf8((const utf8_t *)text,n,NULL,raw);
        set_graphemebreaks_utf8((const utf8_t *)text,n,NULL,graph);
        CHECK(amdt_unicode_boundaries(text,n,flags,n)==AMDT_OK);
        for(k=0;k<n;k++) {
            unsigned exact=0;
            if(graph[k]==GRAPHEMEBREAK_BREAK)
                exact=AMDT_U_GRAPHEME|(raw[k]==LINEBREAK_MUSTBREAK?AMDT_U_HARD:0)|
                      (k+1<n && raw[k]==LINEBREAK_ALLOWBREAK?AMDT_U_SOFT:0);
            if(k+1==n) exact|=AMDT_U_END;
            if(flags[k]!=exact) {
                if(differ++<5) fprintf(stderr,"[%.*s] at %zu: %u, provider %u\n",(int)n,text,k,flags[k],exact);
                break;
            }
        }
    }
    CHECK(!differ);
    fprintf(stderr,"%u random texts break as by the provider alone\n",round);
}

int main(int argc,char **argv)
{
    FILE *f,*baseline=NULL;
    char line[65536],utf8[CAP],record[128],saved[128];
    unsigned char expected[CAP],trailing[CAP];
    unsigned lineno=0,cases=0,raw_cases=0,raw_diffs=0,profile_cases=0,profile_diffs=0;
    unsigned suppressed=0,opportunities=0,internal=0,baseline_diffs=0;
    unsigned strict_cases=0,strict_diffs=0,strict_fixed=0,strict_added=0;
    const char *profile;
    int checking,candidate15,candidate17;
    CHECK(argc==3 || argc==4);
    pieces();
    profile=argc==4?argv[3]:"--baseline-15.1";
    candidate15=!strcmp(profile,"--candidate-15.1");
    candidate17=!strcmp(profile,"--candidate-17");
    CHECK(candidate15 || candidate17 || !strcmp(profile,"--baseline-15.1"));
    f=fopen(argv[1],"r"); CHECK(f);
    checking=strcmp(argv[2],"--report")!=0;
    if(checking) { baseline=fopen(argv[2],"r"); CHECK(baseline); }
    while(fgets(line,sizeof(line),f)) {
        char *p,*token,*end,*raw,*strict,*graph;
        unsigned char *flags;
        size_t n=0,i,scalar=0;
        int raw_bad=0,profile_bad=0,strict_bad=0;
        lineno++;
        CHECK(strchr(line,'\n') || feof(f));
        p=strchr(line,'#'); if(p) *p=0;
        token=strtok(line," \t\r\n");
        if(!token) continue;
        CHECK(!strcmp(token,"×"));
        memset(expected,0,sizeof(expected));
        memset(trailing,0,sizeof(trailing));
        while((token=strtok(NULL," \t\r\n"))) {
            unsigned long cp=strtoul(token,&end,16);
            CHECK(*token && !*end && cp<=0x10ffff && n+4<=CAP);
            n+=encode((uint32_t)cp,utf8+n);
            token=strtok(NULL," \t\r\n");
            CHECK(token && (!strcmp(token,"÷") || !strcmp(token,"×")));
            expected[n-1]=(unsigned char)!strcmp(token,"÷");
            trailing[n-1]=1;
        }
        CHECK(n && expected[n-1]); cases++;
        /* Exact-size allocations make ASan catch writes beyond the supplied
         * span, including upstream deferred quote/decimal fixups. */
        raw=malloc(n); strict=malloc(n); graph=malloc(n); flags=malloc(n);
        CHECK(raw && strict && graph && flags);
        memset(raw,0xa5,n); memset(strict,0xa5,n);
        memset(graph,0xa5,n); memset(flags,0xa5,n);
        set_linebreaks_utf8((const utf8_t *)utf8,n,NULL,raw);
        /* Isolate the provider's strict CJ treatment from its language-neutral
         * default: a diagnostic only, never fed into the AMDT adapter. */
        set_linebreaks_utf8((const utf8_t *)utf8,n,"-strict",strict);
        set_graphemebreaks_utf8((const utf8_t *)utf8,n,NULL,graph);
        CHECK(amdt_unicode_boundaries(utf8,n,flags,n)==AMDT_OK);
        for(i=0;i<n;i++) {
            unsigned char exact=0;
            int is_graph=graph[i]==GRAPHEMEBREAK_BREAK;
            int is_end=i+1==n;
            int actual=allowed((unsigned char)raw[i]);
            int exp=expected[i];
            int strict_actual=allowed((unsigned char)strict[i]);
            if(!trailing[i]) {
                CHECK(raw[i]==LINEBREAK_INSIDEACHAR && strict[i]==LINEBREAK_INSIDEACHAR && graph[i]==GRAPHEMEBREAK_INSIDEACHAR);
                CHECK(!flags[i]);
                continue;
            }
            scalar++;
            CHECK(raw[i]==LINEBREAK_MUSTBREAK || raw[i]==LINEBREAK_ALLOWBREAK ||
                  raw[i]==LINEBREAK_NOBREAK || (is_end && raw[i]==LINEBREAK_INDETERMINATE));
            CHECK(strict[i]==LINEBREAK_MUSTBREAK || strict[i]==LINEBREAK_ALLOWBREAK ||
                  strict[i]==LINEBREAK_NOBREAK || (is_end && strict[i]==LINEBREAK_INDETERMINATE));
            CHECK(graph[i]==GRAPHEMEBREAK_BREAK || graph[i]==GRAPHEMEBREAK_NOBREAK);
            if(is_graph) {
                exact=AMDT_U_GRAPHEME;
                if(raw[i]==LINEBREAK_MUSTBREAK) exact|=AMDT_U_HARD;
                if(!is_end && raw[i]==LINEBREAK_ALLOWBREAK) exact|=AMDT_U_SOFT;
            }
            if(is_end) {
                exact|=AMDT_U_END;
                CHECK(is_graph && (raw[i]==LINEBREAK_INDETERMINATE || raw[i]==LINEBREAK_MUSTBREAK));
            }
            /* AMDT always exposes the end of a span; it is not a soft break. */
            CHECK(flags[i]==exact);
            if(is_end) continue; /* LB3 forced end, independent of provider's streaming sentinel */
            internal++;
            if(exp) opportunities++;
            if(exp && !is_graph) suppressed++;
            if(strict_actual!=exp) { strict_bad=1; strict_diffs++; }
            if(actual!=exp && strict_actual==exp) strict_fixed++;
            if(actual==exp && strict_actual!=exp) strict_added++;
            if(actual!=exp) {
                raw_bad=1; raw_diffs++;
                /* 1-based file line and scalar position after which the break occurs. */
                CHECK(snprintf(record,sizeof(record),"%u %zu %d %d\n",lineno,scalar,exp,actual)>0);
                if(baseline) {
                    if(!fgets(saved,sizeof(saved),baseline) || strcmp(record,saved)) {
                        if(baseline_diffs<15) fprintf(stderr,"Unexpected raw difference: %s",record);
                        baseline_diffs++;
                    }
                } else fputs(record,stdout);
            }
            if(!!(flags[i]&(AMDT_U_HARD|AMDT_U_SOFT))!=(exp && is_graph)) {
                profile_bad=1; profile_diffs++;
            }
        }
        raw_cases+=(unsigned)raw_bad; profile_cases+=(unsigned)profile_bad; strict_cases+=(unsigned)strict_bad;
        free(raw); free(strict); free(graph); free(flags);
    }
    CHECK(!ferror(f)); fclose(f);
    if(baseline) {
        if(fgets(saved,sizeof(saved),baseline)) { fprintf(stderr,"Missing expected difference: %s",saved); baseline_diffs++; }
        CHECK(!ferror(baseline)); fclose(baseline);
    }
    fprintf(stderr,"LineBreakTest %s: %u cases, %u internal scalar boundaries, %u expected opportunities\n",candidate17?"17.0":"15.1",cases,internal,opportunities);
    fprintf(stderr,"Raw provider: %u/%u cases matched; %u differing boundaries in %u cases\n",cases-raw_cases,cases,raw_diffs,raw_cases);
    fprintf(stderr,"Strict CJ probe: %u/%u cases matched; %u differing boundaries (%u fixed, %u added)\n",
            cases-strict_cases,cases,strict_diffs,strict_fixed,strict_added);
    fprintf(stderr,"Grapheme-safe profile: %u/%u cases matched; %u differing boundaries in %u cases; %u expected opportunities suppressed inside graphemes\n",
            cases-profile_cases,cases,profile_diffs,profile_cases,suppressed);
    CHECK(!baseline_diffs);
    if(candidate17) CHECK(cases==19338u && internal==41149u && opportunities==12639u);
    else CHECK(cases==10274u && internal==22476u && opportunities==6864u);
    if(checking) {
        if(candidate17) {
            CHECK(raw_diffs==157u && raw_cases==142u);
            CHECK(strict_diffs==0u && strict_cases==0u && strict_fixed==157u && strict_added==0u);
            CHECK(profile_diffs==157u && profile_cases==142u && suppressed==1388u);
        } else if(candidate15) {
            CHECK(raw_diffs==155u && raw_cases==139u);
            CHECK(strict_diffs==36u && strict_cases==35u && strict_fixed==119u && strict_added==0u);
            CHECK(profile_diffs==151u && profile_cases==135u && suppressed==696u);
        } else {
            CHECK(raw_diffs==771u && raw_cases==740u);
            CHECK(strict_diffs==652u && strict_cases==636u && strict_fixed==119u && strict_added==0u);
            CHECK(profile_diffs==618u && profile_cases==589u && suppressed==696u);
        }
        fprintf(stderr,"Exact known raw differences reproduced; adapter invariants passed. Not full UAX #14 conformance.\n");
    }
    return 0;
}
