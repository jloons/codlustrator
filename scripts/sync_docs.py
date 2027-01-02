#!/usr/bin/env python3
"""Synchronize delimited generated reference tables in docs/ and skills/ from the live binary."""

import argparse
import os
import re
import subprocess
import sys
from pathlib import Path

REPO_ROOT = Path(__file__).resolve().parent.parent


def find_binary(explicit: str | None) -> Path:
    if explicit:
        p = Path(explicit)
        if p.is_file():
            return p
        raise SystemExit(f"error: binary not found at {p}")
    for rel in ("build/debug/bin/codlustrator", "build/release/bin/codlustrator"):
        p = REPO_ROOT / rel
        if p.is_file():
            return p
    raise SystemExit("error: build codlustrator first (scons or scons mode=release)")


def query_schema(bin_path: Path, topic: str) -> str:
    res = subprocess.run(
        [str(bin_path), "schema", topic],
        check=True,
        capture_output=True,
        text=True,
    )
    return res.stdout.strip() + "\n"


def sync_block(path: Path, tag: str, content: str, check_only: bool) -> bool:
    text = path.read_text(encoding="utf-8")
    begin = f"<!-- BEGIN GENERATED: {tag} -->"
    end = f"<!-- END GENERATED: {tag} -->"
    pattern = re.compile(re.escape(begin) + r".*?" + re.escape(end), re.DOTALL)
    if not pattern.search(text):
        raise SystemExit(f"error: markers {begin} .. {end} not found in {path}")
    replacement = f"{begin}\n{content}{end}"
    updated = pattern.sub(lambda _: replacement, text, count=1)
    if updated == text:
        return True
    if check_only:
        print(f"out of sync: {path.relative_to(REPO_ROOT)} ({tag})", file=sys.stderr)
        return False
    path.write_text(updated, encoding="utf-8")
    print(f"updated: {path.relative_to(REPO_ROOT)} ({tag})")
    return True


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--check", action="store_true", help="Fail if any generated block is stale")
    parser.add_argument("--bin", default=None, help="Path to codlustrator binary")
    args = parser.parse_args()

    bin_path = find_binary(args.bin)
    schema_md = query_schema(bin_path, "markdown-schema")
    subschema_md = query_schema(bin_path, "markdown-subschemas")
    anim_md = query_schema(bin_path, "markdown-animatable")
    cli_md = query_schema(bin_path, "markdown-cli")

    targets = [
        (REPO_ROOT / "skills/codlustrator/SKILL.md", "CLI_REFERENCE", cli_md),
        (REPO_ROOT / "skills/codlustrator/SKILL.md", "ANIMATABLE_REFERENCE", anim_md),
        (REPO_ROOT / "skills/codlustrator/SKILL.md", "SCHEMA_REFERENCE", schema_md),
        (REPO_ROOT / "skills/codlustrator/SKILL.md", "SUBSCHEMA_REFERENCE", subschema_md),
        (REPO_ROOT / "docs/language.md", "ANIMATABLE_REFERENCE", anim_md),
        (REPO_ROOT / "docs/language.md", "SCHEMA_REFERENCE", schema_md),
        (REPO_ROOT / "docs/language.md", "SUBSCHEMA_REFERENCE", subschema_md),
        (REPO_ROOT / "core/docs/animation.md", "ANIMATABLE_REFERENCE", anim_md),
        (REPO_ROOT / "cli/docs/cli.md", "CLI_REFERENCE", cli_md),
    ]

    all_ok = True
    for path, tag, content in targets:
        if not sync_block(path, tag, content, args.check):
            all_ok = False
    return 0 if all_ok else 1


if __name__ == "__main__":
    sys.exit(main())
