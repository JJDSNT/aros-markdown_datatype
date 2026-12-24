#!/usr/bin/env python3
"""Compare the actual semantic tree to upstream spec examples.

The HTML-shaped projection is a diagnostic interchange format ONLY: no DOM,
network, browser, native HTML rendering, or execution. Raw HTML spans are
passed through only to compare grammar with the test oracle, never to render
an AROS document. Only standard Python modules are used.
"""
import argparse
import hashlib
import html
from html.parser import HTMLParser
import json
from pathlib import Path
import re
import subprocess
import sys
from urllib.parse import quote

FENCE = "`" * 32
BLOCK_TAGS = set("address article aside blockquote details div dl dt dd fieldset figcaption figure footer form h1 h2 h3 h4 h5 h6 header hr li main nav ol p pre section table tbody td th thead tfoot tr ul".split())
TAGS = {
    "quote": "blockquote", "unordered_list": "ul", "ordered_list": "ol",
    "list_item": "li", "paragraph": "p", "table": "table", "table_head": "thead",
    "table_body": "tbody", "table_row": "tr", "table_header": "th",
    "table_cell": "td", "emphasis": "em", "strong": "strong",
    "link": "a", "inline_code": "code", "strike": "del",
}
BLOCKS = {
    "quote", "unordered_list", "ordered_list", "list_item", "rule", "heading",
    "code_block", "html_block", "paragraph", "table", "table_head", "table_body",
    "table_row", "table_header", "table_cell",
}

def examples(path):
    section = None
    state = 0
    markdown, expected = [], []
    number = 0
    for line in path.read_text(encoding="utf-8").splitlines(keepends=True):
        bare = line.rstrip("\r\n")
        if state == 0:
            if bare == FENCE + " example" or bare.startswith(FENCE + " example "):
                state, markdown, expected = 1, [], []
            elif bare.startswith("## "):
                section = bare[3:]
        elif state == 1:
            if bare == ".":
                state = 2
            else:
                markdown.append(line)
        elif bare == FENCE:
            number += 1
            yield number, section, "".join(markdown).replace("→", "\t"), "".join(expected).replace("→", "\t")
            state = 0
        else:
            expected.append(line)
    if state:
        raise ValueError(f"incomplete example in {path}")

def attr(s):
    return html.escape(s, quote=True)

def url(s):
    # The semantic API stores decoded targets, not renderer percent encoding.
    # Preserve valid URL punctuation/percent escapes; encode UTF-8 and spaces.
    return attr(quote(s, safe=":/?#@!$&'()*+,;=%-._~"))

class Projection:
    def __init__(self, tree, source):
        self.nodes = tree["nodes"]
        self.seen = set()
        if tree["source_bytes"] != len(source.encode("utf-8")):
            raise ValueError("source length changed")
        if not self.nodes or self.nodes[0]["kind"] != "document":
            raise ValueError("no document root")

    def children(self, node):
        i = node["first_child"]
        while i is not None:
            if not isinstance(i, int) or not node["id"] < i < len(self.nodes):
                raise ValueError("invalid child index")
            child = self.nodes[i]
            if child["id"] != i or child["parent"] != node["id"]:
                raise ValueError("inconsistent parent/child")
            self.visit(child)
            yield child
            i = child["next_sibling"]

    def visit(self, node):
        if node["id"] in self.seen:
            raise ValueError("duplicate/cyclic semantic node")
        # Model promises preorder IDs. Reject if traversal disagrees.
        if node["id"] != len(self.seen):
            raise ValueError("semantic nodes not in document order")
        self.seen.add(node["id"])

    def plain(self, node):
        kind = node["kind"]
        if kind in ("text", "code_text"):
            return node["text"]
        if kind == "html_text":
            return node["text"]
        if kind in ("soft_break", "hard_break"):
            return "\n"
        return "".join(self.plain(c) for c in self.children(node))

    def render(self, n, tight=False):
        k, text = n["kind"], n["text"]
        if k in ("text", "code_text"):
            return html.escape(text, quote=False)
        if k == "html_text":
            return text
        if k == "soft_break":
            return "\n"
        if k == "hard_break":
            return "<br />\n"
        if k == "rule":
            return "<hr />\n"
        if k == "image":
            alt = "".join(self.plain(c) for c in self.children(n))
            title = ' title="' + attr(n["title"]) + '"' if n["title"] else ""
            return '<img src="' + url(n["target"]) + '" alt="' + attr(alt) + '"' + title + " />"
        if k == "code_block":
            lang = ' class="language-' + attr(n["target"]) + '"' if n["target"] else ""
            return "<pre><code" + lang + ">" + "".join(self.render(c) for c in self.children(n)) + "</code></pre>\n"
        if k in ("document", "html_block"):
            return "".join(self.render(c) for c in self.children(n))
        if k == "heading":
            tag = "h" + str(n["heading_level"])
        else:
            tag = TAGS[k]
        attrs = ""
        if k == "ordered_list" and n["ordered_start"] != 1:
            attrs += ' start="' + str(n["ordered_start"]) + '"'
        if k == "link":
            attrs += ' href="' + url(n["target"]) + '"'
            if n["title"]:
                attrs += ' title="' + attr(n["title"]) + '"'
        if k in ("table_header", "table_cell") and n["alignment"]:
            attrs += ' align="' + {1: "left", 2: "center", 3: "right"}[n["alignment"]] + '"'
        if k in ("ordered_list", "unordered_list"):
            content = "\n" + "".join(self.render(c, bool(n["tight"])) for c in self.children(n))
        elif k == "list_item":
            content = ""
            task = n["task"]
            if task:
                content = '<input type="checkbox" disabled=""' + (' checked=""' if task == 2 else "") + " /> "
            for c in self.children(n):
                if c["kind"] in BLOCKS and not (tight and c["kind"] == "paragraph"):
                    if content and not content.endswith("\n"):
                        content += "\n"
                    elif not content:
                        content = "\n"
                content += self.render(c, tight)
        else:
            content = "".join(self.render(c) for c in self.children(n))
            if k in ("quote", "table", "table_head", "table_body", "table_row"):
                content = "\n" + content
        if k == "paragraph" and tight:
            return content
        return "<" + tag + attrs + ">" + content + "</" + tag + ">" + ("\n" if k in BLOCKS else "")

    def run(self):
        root = self.nodes[0]
        if root["id"] != 0 or root["parent"] is not None or root["next_sibling"] is not None:
            raise ValueError("invalid document root")
        self.visit(root)
        out = self.render(root)
        if len(self.seen) != len(self.nodes):
            raise ValueError("unreachable semantic nodes")
        return out

class Canonical(HTMLParser):
    """Normalize only rendering syntax/ASCII whitespace outside pre blocks."""
    def __init__(self):
        super().__init__(convert_charrefs=True)
        self.tokens = []
        self.pre = 0

    def data(self, s):
        if self.tokens and self.tokens[-1][0] == "text" and self.tokens[-1][2] == self.pre:
            old = self.tokens.pop()
            s = old[1] + s
        self.tokens.append(("text", s, self.pre))

    def handle_data(self, s):
        self.data(s)

    def handle_starttag(self, tag, attrs):
        if tag in ("pre", "code"):
            self.pre += 1
        self.tokens.append(("tag", tag, tuple(sorted((k, v if v is not None else "") for k, v in attrs))))

    def handle_startendtag(self, tag, attrs):
        self.handle_starttag(tag, attrs)

    def handle_endtag(self, tag):
        self.tokens.append(("end", tag))
        if tag in ("pre", "code"):
            self.pre = max(0, self.pre - 1)

    def handle_comment(self, s):
        self.tokens.append(("comment", s))

    def handle_decl(self, s):
        self.tokens.append(("decl", s))

    def unknown_decl(self, s):
        self.tokens.append(("unknown_decl", s))

    def handle_pi(self, s):
        self.tokens.append(("pi", s))

    def finish(self):
        result = []
        for i, t in enumerate(self.tokens):
            if t[0] != "text" or t[2]:
                result.append(t)
                continue
            s = re.sub(r"[ \t\n\r\f]+", " ", t[1])
            prev = self.tokens[i-1] if i else None
            nxt = self.tokens[i+1] if i+1 < len(self.tokens) else None
            if prev is None or (prev[0] in ("tag", "end") and prev[1] in BLOCK_TAGS | {"br"}):
                s = s.lstrip(" ")
            if nxt is None or (nxt[0] in ("tag", "end") and nxt[1] in BLOCK_TAGS):
                s = s.rstrip(" ")
            if s:
                result.append(("text", s, t[2]))
        return result

def canonical(s):
    c = Canonical()
    c.feed(s)
    c.close()
    return c.finish()

def check(dump, markdown, gfm):
    args = [str(dump)] + (["--gfm"] if gfm else []) + ["-"]
    p = subprocess.run(args, input=markdown.encode("utf-8"), capture_output=True, timeout=10)
    if p.returncode:
        raise RuntimeError(f"dump failed ({p.returncode}): {p.stderr[:300]!r}")
    tree = json.loads(p.stdout)
    got = Projection(tree, markdown).run()
    return got

def check_display(exe, markdown, gfm):
    # Independent width-unconstrained layout differential, not an HTML
    # oracle. The C test checks semantic/display roundtrips and every
    # emitted fragment's text, node, style, link and image attribution.
    p = subprocess.run([str(exe.resolve()), "--gfm" if gfm else "--commonmark"],
                       input=markdown.encode("utf-8"), capture_output=True, timeout=10)
    if p.returncode:
        raise RuntimeError(f"display projection failed ({p.returncode}): {p.stderr[:500]!r}")
    return int(p.stdout)

# Coverage guards: fail if the exact corpus format, selection or totals change.
CORPORA = (
    ("commonmark-0.31.2.txt", False, 652, 652),
    ("gfm-0.29.txt", True, 672, 24),
    ("gfm-extensions.txt", True, 30, 27),
)

# Number of independently validated scopes of the pinned semantic model,
# including headings, cells and direct inline groups in tight list items.
DISPLAY_EXPECTED_SCOPES = {"commonmark-0.31.2.txt":728, "gfm-0.29.txt":64,
                           "gfm-extensions.txt":176}

def matches(got, want):
    return got == want or canonical(got) == canonical(want)

def reference_output(exe, markdown, gfm):
    p = subprocess.run([str(exe.resolve())] + (["--gfm"] if gfm else []),
                       input=markdown.encode("utf-8"), capture_output=True, timeout=10)
    if p.returncode:
        raise RuntimeError(f"reference failed ({p.returncode}): {p.stderr[:300]!r}")
    return p.stdout.decode("utf-8")

def check_normalizer():
    # A broken diagnostic must not make a semantic regression look green.
    assert matches("<p>a  b</p>\n","<p>a b</p>")
    assert not matches("<p>a<b>b</b></p>","<p>a<em>b</em></p>")
    assert not matches("<p>a b</p>","<p>ab</p>")
    assert not matches("<p>a b</p>","<p>a b</p>")  # NBSP
    assert not matches("<p><code>a  b</code></p>","<p><code>a b</code></p>")
    assert not matches("<pre><code>a\tb\n</code></pre>","<pre><code>a b\n</code></pre>")
    assert not matches('<a href="/a">x</a>','<a href="/b">x</a>')
    assert not matches("<table><tr><td>a</td></tr></table>","<table><tr><td>a</td><td></td></tr></table>")
    assert matches("<br/>","<br />")

def main():
    check_normalizer()
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("dump", type=Path)
    p.add_argument("--spec-dir", type=Path, default=Path("build/deps/specs"))
    p.add_argument("--known", type=Path, default=Path("tests/conformance-known.json"))
    p.add_argument("--reference", type=Path, help="optional pinned MD4C HTML oracle")
    p.add_argument("--display", type=Path, help="optional logical display/layout differential executable")
    p.add_argument("--report", type=Path)
    args = p.parse_args()
    known = {}
    for entry in json.loads(args.known.read_text()):
        key = (entry["corpus"], entry["example"])
        if key in known or entry["category"] not in {"upstream", "profile"}:
            raise ValueError("invalid/duplicate reviewed difference")
        known[key] = entry
    failures, unexpected, counts, observed = [], [], {}, set()
    display_counts = {}
    same = 0
    for corpus, gfm, expected_total, expected_selected in CORPORA:
        cases = list(examples(args.spec_dir / corpus))
        if len(cases) != expected_total:
            raise ValueError(f"{corpus}: expected {expected_total} examples, found {len(cases)}")
        counts[corpus] = {"total":0, "matches":0, "crash_only":0,
                          "upstream":0, "profile":0, "unexpected":0}
        stats = counts[corpus]
        display_count = 0
        for num, section, md, want in cases:
            # GFM 0.29 has an older CommonMark baseline. Only the tagged
            # extension sections are evaluated; 0.31.2 is exercised above.
            if corpus == "gfm-0.29.txt" and "(extension)" not in (section or ""):
                continue
            # Extra cmark-gfm suite: exclude only footnote sections,
            # which are outside our selected GFM profile.
            if corpus == "gfm-extensions.txt" and section not in {
                "Tables", "Strikethroughs", "Autolinks", "HTML tag filter", "Task lists", "Interop"
            }:
                continue
            stats["total"] += 1
            key = (corpus, num)
            if args.display:
                try:
                    display_count += check_display(args.display, md, gfm)
                except (RuntimeError, ValueError, subprocess.TimeoutExpired) as e:
                    raise RuntimeError(f"{key}: display differential: {e}") from e
            # What the class adds to these specifications may not change them.
            if "[^" not in md:
                flags = ["--gfm"] if gfm else []
                plain, noted = (subprocess.run([str(args.dump.resolve()), *flags, *more, "-"], input=md.encode("utf-8"),
                                               capture_output=True, timeout=10).stdout for more in ([], ["--footnotes"]))
                if plain != noted:
                    unexpected.append(f"{key}: changed by footnotes")
                same += 1
            got = check(args.dump.resolve(), md, gfm)
            if key == ("gfm-extensions.txt", 20):
                if want.strip() != "<IGNORE>" or key in known:
                    raise ValueError("crash-only oracle changed")
                stats["crash_only"] += 1
                continue
            if matches(got, want):
                stats["matches"] += 1
                if key in known:
                    unexpected.append(f"{key}: now matches; remove obsolete reviewed difference")
                continue
            digest = hashlib.sha256(got.encode("utf-8")).hexdigest()
            record = {"corpus": corpus, "example": num, "section": section,
                      "markdown": md, "expected": want, "actual": got, "sha256": digest}
            entry = known.get(key)
            if entry is None or entry["actual_sha256"] != digest:
                stats["unexpected"] += 1
                unexpected.append(f"{key}: new or changed difference ({digest})")
            else:
                observed.add(key)
                stats[entry["category"]] += 1
                record["category"] = entry["category"]
                record["reason"] = entry["reason"]
                if args.reference and entry["category"] == "upstream":
                    ref = reference_output(args.reference, md, gfm)
                    reproduced = matches(ref, got) and not matches(ref, want)
                    record["reference_reproduced"] = reproduced
                    if not reproduced:
                        unexpected.append(f"{key}: pinned MD4C no longer reproduces the difference")
            failures.append(record)
        if stats["total"] != expected_selected:
            raise ValueError(f"{corpus}: incorrect selected coverage {stats['total']}")
        if args.display:
            if display_count != DISPLAY_EXPECTED_SCOPES[corpus]:
                raise ValueError(f"{corpus}: display scope coverage changed: {display_count}")
            display_counts[corpus] = {"examples":stats["total"], "scopes":display_count}
            print(f"{corpus}: {display_count} display scopes across {stats['total']} examples match layout")
        print(f"{corpus}: {stats['matches']}/{stats['total']} semantic projection matches; "
              f"{stats['crash_only']} crash-only; {stats['upstream']} upstream, "
              f"{stats['profile']} profile, {stats['unexpected']} unexpected")
    for key in sorted(set(known)-observed):
        unexpected.append(f"{key}: reviewed difference not reproduced")
    for f in failures:
        print(f"{f['corpus']} #{f['example']} [{f.get('category','UNEXPECTED')}] "
              f"{f.get('reason',f['section'])}")
    for message in unexpected:
        print("REGRESSION:", message, file=sys.stderr)
    total=sum(v["total"] for v in counts.values())
    passed=sum(v["matches"] for v in counts.values())
    crash=sum(v["crash_only"] for v in counts.values())
    if args.report:
        report = {"counts":counts,"failures":failures,"unexpected":unexpected}
        if args.display:
            report["display_projection"] = display_counts
        args.report.write_text(json.dumps(report,ensure_ascii=False,indent=2)+"\n")
    print(f"{same} examples without a footnote were also read with footnotes")
    print(f"{passed}/{total} matched, {crash} crash-only passed, "
          f"{len(failures)} differences, {len(unexpected)} regression findings")
    return 1 if unexpected else 0

if __name__ == "__main__":
    sys.exit(main())
