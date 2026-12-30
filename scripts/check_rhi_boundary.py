#!/usr/bin/env python3

from __future__ import annotations

import sys
from pathlib import Path
from typing import Iterable, Iterator, NamedTuple

REPO_ROOT = Path(__file__).resolve().parents[1]

SOURCE_EXTENSIONS = {
  ".c",
  ".cc",
  ".cpp",
  ".cxx",
  ".h",
  ".hh",
  ".hpp",
  ".hxx",
  ".inl",
}

# Shared code: no glad, no GL headers/calls, no GLFW.
FORBIDDEN_GLFW_ROOTS = (
  "engine/src/core",
  "engine/src/render",
  "engine/src/scene",
  "game",
  "engine/include/engine/core",
  "engine/include/engine/render",
  "engine/include/engine/scene",
)

# Platform/input code may use GLFW for windowing/input, but must not pull in
# glad or make raw OpenGL calls.
PLATFORM_ROOTS = (
  "engine/src/platform",
  "engine/src/input",
  "engine/include/engine/platform",
  "engine/include/engine/input",
)


class Rule(NamedTuple):
  name: str
  pattern: str


def _compile(pattern: str):
  import re

  return re.compile(pattern)


RULES: dict[str, Rule] = {
  "glad_include": Rule(
    "glad_include",
    r'^\s*#\s*include\s*[<"]glad/',
  ),
  "gl_include": Rule(
    "gl_include",
    r'^\s*#\s*include\s*[<"](?:GL|GLES[0-9]*)/',
  ),
  "glfw_include": Rule(
    "glfw_include",
    r'^\s*#\s*include\s*[<"]GLFW/',
  ),
  "raw_gl_call": Rule(
    "raw_gl_call",
    r"\bgl[A-Z][A-Za-z0-9_]*\s*\(",
  ),
  "glad_call": Rule(
    "glad_call",
    r"\bglad[A-Za-z0-9_]*\s*\(",
  ),
  "glfw_call": Rule(
    "glfw_call",
    r"\bglfw[A-Za-z0-9_]*\s*\(",
  ),
  "glfw_symbol": Rule(
    "glfw_symbol",
    r"\bGLFW[A-Za-z0-9_]*\b",
  ),
}

COMPILED_RULES = {name: _compile(rule.pattern) for name, rule in RULES.items()}


class Diagnostic(NamedTuple):
  path: Path
  line: int
  reason: str

  def format(self) -> str:
    try:
      display_path = self.path.relative_to(REPO_ROOT)
    except ValueError:
      display_path = self.path
    return f"{display_path}:{self.line}: {self.reason}"


def _strip_comments(text: str) -> str:
  out: list[str] = []
  i = 0
  n = len(text)
  state = "code"
  raw_delim = ""
  while i < n:
    ch = text[i]
    nxt = text[i + 1] if i + 1 < n else ""

    if state == "code":
      if ch == "/" and nxt == "/":
        out.extend("  ")
        i += 2
        state = "line_comment"
        continue
      if ch == "/" and nxt == "*":
        out.extend("  ")
        i += 2
        state = "block_comment"
        continue
      if ch == "R" and nxt == '"':
        j = i + 2
        delim_start = j
        while j < n and text[j] not in "()\\\n":
          j += 1
        if j < n and text[j] == "(":
          raw_delim = text[delim_start:j]
          out.append(text[i : j + 1])
          i = j + 1
          state = "raw_string"
          continue
      if ch == '"':
        out.append(ch)
        i += 1
        state = "string"
        continue
      if ch == "'":
        out.append(ch)
        i += 1
        state = "char"
        continue
      out.append(ch)
      i += 1
      continue

    if state == "line_comment":
      if ch == "\n":
        out.append(ch)
        state = "code"
      else:
        out.append(" ")
      i += 1
      continue

    if state == "block_comment":
      if ch == "*" and nxt == "/":
        out.extend("  ")
        i += 2
        state = "code"
        continue
      out.append("\n" if ch == "\n" else " ")
      i += 1
      continue

    if state in ("string", "char"):
      delimiter = '"' if state == "string" else "'"
      out.append(ch)
      i += 1
      if ch == "\\" and i < n:
        out.append(text[i])
        i += 1
        continue
      if ch == delimiter:
        state = "code"
      continue

    if state == "raw_string":
      closing = ")" + raw_delim + '"'
      if text.startswith(closing, i):
        out.append(closing)
        i += len(closing)
        state = "code"
        continue
      out.append("\n" if ch == "\n" else " ")
      i += 1
      continue

  return "".join(out)


def _strip_strings_and_chars(code: str) -> str:
  out: list[str] = []
  i = 0
  n = len(code)
  state = "code"
  raw_delim = ""
  while i < n:
    ch = code[i]

    if state == "code":
      if ch == "R" and i + 1 < n and code[i + 1] == '"':
        j = i + 2
        delim_start = j
        while j < n and code[j] not in "()\\\n":
          j += 1
        if j < n and code[j] == "(":
          raw_delim = code[delim_start:j]
          out.extend(" " * (j + 1 - i))
          i = j + 1
          state = "raw_string"
          continue
      if ch == '"':
        out.append(" ")
        i += 1
        state = "string"
        continue
      if ch == "'":
        out.append(" ")
        i += 1
        state = "char"
        continue
      out.append(ch)
      i += 1
      continue

    if state == "string":
      if ch == "\\" and i + 1 < n:
        out.append(" ")
        out.append("\n" if code[i + 1] == "\n" else " ")
        i += 2
        continue
      out.append("\n" if ch == "\n" else " ")
      i += 1
      if ch == '"':
        state = "code"
      continue

    if state == "char":
      if ch == "\\" and i + 1 < n:
        out.append(" ")
        out.append("\n" if code[i + 1] == "\n" else " ")
        i += 2
        continue
      out.append("\n" if ch == "\n" else " ")
      i += 1
      if ch == "'":
        state = "code"
      continue

    if state == "raw_string":
      closing = ")" + raw_delim + '"'
      if code.startswith(closing, i):
        out.extend(" " * len(closing))
        i += len(closing)
        state = "code"
        continue
      out.append("\n" if ch == "\n" else " ")
      i += 1
      continue

  return "".join(out)


def _iter_files(root: Path) -> Iterator[Path]:
  if not root.exists():
    return
  if root.is_file():
    if root.suffix.lower() in SOURCE_EXTENSIONS:
      yield root
    return
  for path in sorted(root.rglob("*")):
    if path.is_file() and path.suffix.lower() in SOURCE_EXTENSIONS:
      yield path


def _scan_file(
  path: Path,
  *,
  allow_glfw: bool,
) -> list[Diagnostic]:
  raw = path.read_text(encoding="utf-8", errors="replace")
  no_comments = _strip_comments(raw)
  code = _strip_strings_and_chars(no_comments)

  raw_lines = raw.splitlines()
  comment_lines = no_comments.splitlines()
  code_lines = code.splitlines()
  hits: list[Diagnostic] = []

  for index, raw_line in enumerate(raw_lines):
    line_no = index + 1
    include_line = comment_lines[index] if index < len(comment_lines) else ""
    code_line = code_lines[index] if index < len(code_lines) else ""

    if COMPILED_RULES["glad_include"].search(include_line):
      hits.append(
        Diagnostic(
          path,
          line_no,
          "glad header included outside the graphics backend",
        )
      )
    if COMPILED_RULES["gl_include"].search(include_line):
      hits.append(
        Diagnostic(
          path,
          line_no,
          "GL header included outside the graphics backend",
        )
      )

    if not allow_glfw:
      if COMPILED_RULES["glfw_include"].search(include_line):
        hits.append(
          Diagnostic(
            path,
            line_no,
            "GLFW header included outside the platform layer",
          )
        )
      if COMPILED_RULES["glfw_call"].search(code_line):
        hits.append(
          Diagnostic(
            path,
            line_no,
            "GLFW call outside the platform layer",
          )
        )
      if COMPILED_RULES["glfw_symbol"].search(code_line):
        hits.append(
          Diagnostic(
            path,
            line_no,
            "GLFW symbol outside the platform layer",
          )
        )

    if COMPILED_RULES["raw_gl_call"].search(code_line):
      hits.append(
        Diagnostic(
          path,
          line_no,
          "raw OpenGL call outside the graphics backend",
        )
      )
    if COMPILED_RULES["glad_call"].search(code_line):
      hits.append(
        Diagnostic(
          path,
          line_no,
          "glad call outside the graphics backend",
        )
      )

  # De-duplicate identical diagnostics while preserving order.
  seen: set[tuple[Path, int, str]] = set()
  unique: list[Diagnostic] = []
  for hit in hits:
    key = (hit.path, hit.line, hit.reason)
    if key not in seen:
      seen.add(key)
      unique.append(hit)
  return unique


def scan(roots: Iterable[tuple[Path, bool]]) -> list[Diagnostic]:
  diagnostics: list[Diagnostic] = []
  for root, allow_glfw in roots:
    for path in _iter_files(root):
      diagnostics.extend(_scan_file(path, allow_glfw=allow_glfw))
  diagnostics.sort(key=lambda d: (str(d.path), d.line, d.reason))
  return diagnostics


def main(argv: list[str] | None = None) -> int:
  del argv  # Reserved for future options.
  roots: list[tuple[Path, bool]] = []
  for rel in FORBIDDEN_GLFW_ROOTS:
    roots.append((REPO_ROOT / rel, False))
  for rel in PLATFORM_ROOTS:
    roots.append((REPO_ROOT / rel, True))

  diagnostics = scan(roots)
  for diagnostic in diagnostics:
    print(diagnostic.format())
  if diagnostics:
    print(
      f"RHI boundary check failed with {len(diagnostics)} violation(s).",
      file=sys.stderr,
    )
    return 1
  return 0


if __name__ == "__main__":
  raise SystemExit(main(sys.argv[1:]))
