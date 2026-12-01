#!/usr/bin/env python3
"""Builds the Polix manual web page from docs/polix_manual.md (no dependencies).

    python3 docs/manual_site/build.py OUT_DIR

Writes OUT_DIR/polix/index.html (the manual, rendered in the browser with marked) plus
OUT_DIR/index.html and OUT_DIR/.nojekyll. OUT_DIR is normally a checkout of the
`tracker-polix/pages` branch, which GitHub Pages serves:
https://cyopstudio.github.io/tracker-cycles/polix/
"""
import json
import os
import re
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.abspath(os.path.join(HERE, "..", ".."))
SOURCE_URL = "https://github.com/CyopStudio/tracker-cycles/blob/tracker-polix/develop/docs/polix_manual.md"

ROOT_INDEX = """<!doctype html>
<html lang="en"><head><meta charset="utf-8"><meta name="viewport" content="width=device-width, initial-scale=1">
<title>Tracker Firmware Docs</title>
<style>:root{--bg:#f7f7f5;--text:#1d1f23;--link:#1f5fbf}
@media (prefers-color-scheme: dark){:root:not([data-theme="light"]){--bg:#15171a;--text:#e4e6ea;--link:#79b8ff}}
:root[data-theme="dark"]{--bg:#15171a;--text:#e4e6ea;--link:#79b8ff}
body{margin:0;padding:40px 16px;background:var(--bg);color:var(--text);font:16px/1.6 system-ui,sans-serif}
main{max-width:640px;margin:0 auto}a{color:var(--link)}</style></head>
<body><main><h1>Tracker firmware docs</h1>
<ul><li><a href="polix/">Polix</a> &mdash; Metropolix-style sequencer for the original Polyend Tracker (user manual)</li></ul>
</main></body></html>
"""


def main():
    if len(sys.argv) != 2:
        sys.exit(__doc__)
    out = os.path.abspath(sys.argv[1])
    md = open(os.path.join(REPO, "docs", "polix_manual.md"), encoding="utf-8").read()
    version = "?"
    m = re.search(r"tracker-polix ([0-9.]+)", md)
    if m:
        version = m.group(1)
    # JSON string literal, safe inside <script>: no "</" sequences.
    manual_json = json.dumps(md).replace("</", "<\\/")
    html = open(os.path.join(HERE, "template.html"), encoding="utf-8").read()
    html = (html.replace("__MANUAL_JSON__", manual_json)
                .replace("__VERSION__", version)
                .replace("__SOURCE_URL__", SOURCE_URL))
    os.makedirs(os.path.join(out, "polix"), exist_ok=True)
    with open(os.path.join(out, "polix", "index.html"), "w", encoding="utf-8") as f:
        f.write(html)
    root_index = os.path.join(out, "index.html")
    if not os.path.exists(root_index):  # don't overwrite a root page someone else maintains
        with open(root_index, "w", encoding="utf-8") as f:
            f.write(ROOT_INDEX)
    open(os.path.join(out, ".nojekyll"), "w").close()
    print("wrote", os.path.join(out, "polix", "index.html"), f"(manual {version}, {len(html)} bytes)")


if __name__ == "__main__":
    main()
