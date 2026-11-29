"""Filter for ci/lint.sh: reads clang-tidy / cppcheck output on stdin, prints only the issues in framework/ (each
once, with its notes and code lines) and exits 1 if any. Paths are made real first, so framework/../libraries/...
(a library's header included from framework/) is dropped. Usage: ... | python3 ci/lint_filter.py SDK_ROOT
"""
import os, re, sys
def real(path):
    """The real path. On Windows a Git Bash path (/c/dir) is first made a Windows one (C:/dir): realpath would read it
    as a folder c on the current drive, nothing would match, and every issue would be dropped."""
    if os.name == "nt" and re.match(r"^/[A-Za-z]/", path):
        path = path[1] + ":" + path[2:]
    return os.path.realpath(path)


root = real(sys.argv[1])
framework = os.path.join(root, "framework") + os.sep
head = re.compile(r"^(.*?):(\d+):(\d+): (warning|error): ")
note = re.compile(r"^(.*?):(\d+):(\d+): note: ")
summary = re.compile(r"^\d+ (warnings?|errors?)( and \d+ errors?)? generated")
seen, keep, out = set(), False, []
for line in sys.stdin:
    if summary.match(line):
        continue
    m = head.match(line)
    if m:  # an issue: kept if it is in framework/ and not seen yet; its notes and code lines go with it
        path = real(m.group(1))
        key = (path, m.group(2), m.group(3), line[m.end():])
        keep = path.startswith(framework) and key not in seen
        seen.add(key)
        if keep:
            line = os.path.relpath(path, root) + line[len(m.group(1)):]
    elif n := note.match(line):
        if keep:
            line = os.path.relpath(real(n.group(1)), root) + line[len(n.group(1)):]
    elif not line.startswith((" ", "	")):  # not the issue's code or caret line: the build's own output ends it
        keep = False
    if keep:
        out.append(line)
sys.stdout.write("".join(out))
sys.exit(1 if out else 0)
