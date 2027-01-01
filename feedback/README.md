# Agent & User Friction Tracking (`feedback/`)

This directory tracks recurring **usability frictions, misunderstandings, undiscovered capabilities, and deferred suggestions** observed during standalone evaluation rounds of **codlustrator** (e.g., AI agents or human illustrators building complete projects using only the compiled binary).

## Purpose

Instead of making premature breaking changes based on a single report—or ignoring subtle ergonomics issues that repeatedly block real workflows—we measure each friction point empirically across versions:

1. **Log every non-bug friction** in [friction-log.md](friction-log.md) with a stable ID (`FR-XXX`), category, verified root cause, and current mitigation (documentation, schema notes, error hints, or existing feature).
2. **Increment the version counter** after each evaluation round (e.g., `v0.2.0`, `v0.2.1`, `v0.3.0`) whenever an evaluator independently hits the same friction.
3. **Evaluate escalation across rounds:**
   - If a mitigation (better `codlustrator schema` notes, `guide` examples, or actionable diagnostics) drops the hit count to `0` in subsequent rounds, mark it `mitigated`.
   - If a friction **continues repeating across versions despite clear documentation and hints**, treat it as strong empirical evidence of an intuitive workflow block and promote it to a numbered design specification in [specs/](../specs/README.md) for pre-1.0 redesign.

## Categories

- **`undiscovered`** — The capability already exists in `codlustrator`, but the evaluator did not find it and requested or worked around it.
- **`misunderstood`** — The behavior works as designed, but the evaluator assumed different semantics (units, coordinate origin, syntax, or axis convention).
- **`deferred`** — A requested feature or syntax change that is intentionally deferred or reframed to preserve architectural simplicity (e.g., TOON core spec compliance, zero redundant aliases), tracked in case repeated demand justifies revisiting it.

## Status Values

- **`monitoring`** — Active friction being tracked across upcoming test rounds.
- **`mitigated`** — Mitigation shipped and verified to eliminate recurrence in later rounds.
- **`promoted-to-spec`** — Promoted to an active specification in `specs/` for redesign or implementation.
- **`wontfix`** — Deliberately rejected with recorded rationale (still counted if encountered again).

## Recording a New Evaluation Round

1. Keep raw throwaway evaluation projects inside gitignored `tmp/`.
2. Triage findings into:
   - **Bugs** -> fix directly (or track in the active bugfix plan).
   - **Approved new features** -> add to `specs/`.
   - **Undiscovered features, misunderstandings, and deferred suggestions** -> add a new version column in [friction-log.md](friction-log.md) and increment matching `FR-XXX` rows (or append new `FR-XXX` entries).
