"""Host-only Cairo/HarfBuzz rendering boundary smoke probe; no AROS SDK needed."""
import ctypes as C
import ctypes.util
import pathlib
import subprocess
import sys

P, I, U, L, D, S = C.c_void_p, C.c_int, C.c_uint, C.c_ulong, C.c_double, C.c_char_p
def library(name):
    path = ctypes.util.find_library(name)
    if not path:
        raise RuntimeError(f"Missing {name} runtime")
    return C.CDLL(path)
def fn(lib, name, ret, *args):
    f = getattr(lib, name)
    f.restype = ret
    f.argtypes = list(args)
    return f
cairo, hb = library("cairo"), library("harfbuzz")
print("Cairo", fn(cairo, "cairo_version_string", S)().decode(),
      "HarfBuzz", fn(hb, "hb_version_string", S)().decode(), sys.byteorder)

surface = fn(cairo, "cairo_image_surface_create", P, I, I, I)(0, 2, 1)
cr = fn(cairo, "cairo_create", P, P)(surface)
status = fn(cairo, "cairo_status", I, P)
surface_status = fn(cairo, "cairo_surface_status", I, P)
assert surface_status(surface) == 0 and status(cr) == 0
source = fn(cairo, "cairo_set_source_rgba", None, P, D, D, D, D)
rect = fn(cairo, "cairo_rectangle", None, P, D, D, D, D)
fill = fn(cairo, "cairo_fill", None, P)
source(cr, 1, 0, 0, 0.5); rect(cr, 0, 0, 1, 1); fill(cr)
source(cr, 0, 0, 1, 1); rect(cr, 1, 0, 1, 1); fill(cr)
fn(cairo, "cairo_surface_flush", None, P)(surface)
stride = fn(cairo, "cairo_image_surface_get_stride", I, P)(surface)
pixeldata = fn(cairo, "cairo_image_surface_get_data", P, P)(surface)
pixels = C.string_at(pixeldata, stride)
assert stride >= 8
word = int.from_bytes(pixels[:4], sys.byteorder)
a,r,g,b = ((word >> shift) & 255 for shift in (24,16,8,0))
assert (a,r,g,b) == (128,128,0,0)
assert int.from_bytes(pixels[4:8], sys.byteorder) == 0xff0000ff
def straight_argb(premul):
    a,r,g,b = ((premul >> shift) & 255 for shift in (24,16,8,0))
    return bytes([a] + [min(255, (v*255 + a//2)//a) if a else 0 for v in (r,g,b)])
assert straight_argb(word) == bytes.fromhex("80ff0000")
assert straight_argb(0) == bytes(4)
print("PASS Cairo pixel boundary: raw", pixels[:8].hex(), "stride", stride,
      "straight ARGB", straight_argb(word).hex())
for endian in ("little","big"):
    raw = word.to_bytes(4,endian)
    assert straight_argb(int.from_bytes(raw,endian)) == bytes.fromhex("80ff0000")
print("PASS simulated LE/BE conversion (not execution on big-endian hardware)")

class Glyph(C.Structure):
    _fields_ = [("index", L), ("x", D), ("y", D)]
GP = C.POINTER(Glyph)
fn(cairo, "cairo_select_font_face", None, P, S, I, I)(cr, b"DejaVu Sans", 0, 0)
fn(cairo, "cairo_set_font_size", None, P, D)(cr, 20)
scaled = fn(cairo, "cairo_get_scaled_font", P, P)(cr)
toy = fn(cairo, "cairo_scaled_font_text_to_glyphs", I, P,D,D,S,I,C.POINTER(GP),C.POINTER(I),P,P,P)
glyph_free = fn(cairo, "cairo_glyph_free", None, GP)
def cairo_toy(s):
    raw = s.encode("utf8"); gp = GP(); count = I()
    assert toy(scaled,0,0,raw,len(raw),C.byref(gp),C.byref(count),None,None,None) == 0
    result = [gp[i].index for i in range(count.value)]
    glyph_free(gp)
    return result

font_path = pathlib.Path(subprocess.check_output(["fc-match","-f","%{file}","DejaVu Sans"],text=True))
assert font_path.name == "DejaVuSans.ttf", f"Unexpected font: {font_path}"
print("Font:", font_path)
blob = fn(hb,"hb_blob_create_from_file",P,S)(str(font_path).encode())
assert blob
face = fn(hb,"hb_face_create",P,P,U)(blob,0)
font = fn(hb,"hb_font_create",P,P)(face)
fn(hb,"hb_ot_font_set_funcs",None,P)(font)
class GlyphInfo(C.Structure):
    _fields_ = [("codepoint",U),("mask",U),("cluster",U),("var1",U),("var2",U)]
def harfbuzz_shape(s):
    raw = s.encode("utf8")
    buf = fn(hb,"hb_buffer_create",P)()
    fn(hb,"hb_buffer_add_utf8",None,P,S,I,U,I)(buf,raw,len(raw),0,len(raw))
    fn(hb,"hb_buffer_guess_segment_properties",None,P)(buf)
    fn(hb,"hb_shape",None,P,P,P,U)(font,buf,None,0)
    n = U()
    info = fn(hb,"hb_buffer_get_glyph_infos",C.POINTER(GlyphInfo),P,C.POINTER(U))(buf,C.byref(n))
    ids = [info[i].codepoint for i in range(n.value)]
    clusters = [info[i].cluster for i in range(n.value)]
    fn(hb,"hb_buffer_destroy",None,P)(buf)
    return ids,clusters
for sample in ("ação", "a\u0301", "سلام"):
    cg = cairo_toy(sample)
    hg, clusters = harfbuzz_shape(sample)
    assert all(cg) and all(hg)
    print(repr(sample), "Cairo glyphs", cg, "HarfBuzz glyphs", hg, "clusters", clusters)
    if sample == "a\u0301":
        assert len(cg)==2 and len(hg)==1
    if sample == "سلام":
        assert cg != hg and len(cg)==4 and len(hg)==3
print("PASS shaping distinction with fixed host font")
fn(hb,"hb_font_destroy",None,P)(font)
fn(hb,"hb_face_destroy",None,P)(face)
fn(hb,"hb_blob_destroy",None,P)(blob)
fn(cairo,"cairo_destroy",None,P)(cr)
fn(cairo,"cairo_surface_destroy",None,P)(surface)
