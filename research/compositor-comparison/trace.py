"""Print to the debug log when the steps of a layout and a drawing of the class
begin and how long they take (thousands of processor cycles). Changes a COPY of
the class: python3 trace.py COPY/native/markdownclass.c"""
import sys
p=sys.argv[1]; s=open(p).read()
s=s.replace('#define G(o) ((struct Gadget *)(o))','''#define G(o) ((struct Gadget *)(o))
int kprintf(const char *, ...);
static unsigned long long T(void) { unsigned a, d; __asm__ volatile("rdtsc" : "=a"(a), "=d"(d)); return ((unsigned long long)d << 32) | a; }
#define B(n) unsigned long long t_##n = T()
#define E(n) kprintf("TT %s %lu %lu\\n", #n, (unsigned long)(t_##n / 1000), (unsigned long)((T() - t_##n) / 1000))''')
def rep(a,b):
    global s
    assert s.count(a)==1,(a,s.count(a)); s=s.replace(a,b)
def wrap(a,n): rep(a,'{ B(%s); %s E(%s); }'%(n,a,n))
wrap('    status = amdt_textrows_build(data->doc, &options, &rows);','rows')
wrap('        DoSuperMethodA(cl, o, (Msg)&clear);','clear')
wrap('    Permit();\n    FreeLines(old);\n','freeold')
wrap('            status = RebuildLines(cl, o, linelist, font, width, cancellable);','rebuild')
rep('''        Notify(o, msg->gpl_GInfo, tags);
        return range.total;''','''        { B(notify); Notify(o, msg->gpl_GInfo, tags); E(notify); }
        return range.total;''')
rep('''    if (!data->rich)
        return DoSuperMethodA(cl, o, (Msg)msg);
    /* The end of the layout asks''','''    if (!data->rich)
        { IPTR r; B(render); r = DoSuperMethodA(cl, o, (Msg)msg); E(render); return r; }
    /* The end of the layout asks''')
rep('''    NotifyBusy(o, msg->gpl_GInfo, TRUE);
    retval = DoSuperMethodA(cl, o, (Msg)msg);

    return retval + DoAsyncLayout(o, msg);''','''    B(gmlayout);
    { B(busy); NotifyBusy(o, msg->gpl_GInfo, TRUE); E(busy); }
    { B(superlayout); retval = DoSuperMethodA(cl, o, (Msg)msg); E(superlayout); }
    { B(async); retval += DoAsyncLayout(o, msg); E(async); }
    E(gmlayout);
    return retval;''')
rep('    return Layout(cl, o, msg, TRUE);','    { IPTR r; B(layout); r = Layout(cl, o, msg, TRUE); E(layout); return r; }')
rep('    IPTR retval = DoSuperMethodA(cl, o, (Msg)msg);\n\n    /* The superclass redraws','    IPTR retval;\n    { B(superset); retval = DoSuperMethodA(cl, o, (Msg)msg); E(superset); }\n    /* The superclass redraws')
wrap('''        status = ViewLayout(&data->view, data->doc, msg->gpl_GInfo ? msg->gpl_GInfo->gi_Screen : NULL,
                            data->view ? si->si_TopVert  : (LONG)(si->si_TopVert  * si->si_VertUnit  / VIEW_VERT_UNIT),
                            data->view ? si->si_TopHoriz : (LONG)(si->si_TopHoriz * si->si_HorizUnit / VIEW_HORIZ_UNIT),
                            width, height, cancellable);''','viewlayout')
wrap('        DrawView(cl, o, msg->gpr_GInfo, msg->gpr_RPort);','draw')
rep('    data = INST_DATA(cl, o);\n    memset(data, 0, sizeof(*data));','    data = INST_DATA(cl, o);\n    { B(new); E(new); }\n    memset(data, 0, sizeof(*data));')
open(p,'w').write(s)
