# Schema

`schema/audio-bank.schema.json` is the normative, vendored v2.1.0 contract (spec.md VAL-5).
`schema/properties.json` is the normative property vocabulary from spec.md §6.7 — the `(scope,
property)` pairs a parameter target may address, with units and legal ranges.

Both are hand-authored. `packages/validator/src/schema.test.ts` compiles the schema under strict draft
2020-12 and fails if the two property lists drift apart, so a change to one without the other is a red
build.

## Authoring rules

- `$defs` follow document order; `required` appears before `properties`.
- Every `description` is one sentence in designer language — not "the id of the thing" — and states the
  unit for any numeric field (`seconds`, `dB`, `Hz`, `semitones`).
- `examples` live in `schema/examples/`, not inline, so the schema stays readable. Every file there is
  validated by the test suite.
- Rules JSON Schema cannot express are documented on the owning `$comment` and enforced semantically by
  the validator:
  - segment geometry, overlap and jump targets (SEG-1…SEG-7, JMP-1, JMP-6);
  - referential integrity and duplicate parameter targets (LAY-6, PROP-2, PAR-7);
  - envelope monotonicity, domain ranges and `exp` positivity (ENV-2, ENV-3);
  - audio file existence, container, codec and gapless checks (BANK-4, BANK-10…BANK-13);
  - file-name case uniqueness (BANK-6);
- variation-group selector/default-group consistency (PLA-8…PLA-11).
- Anything opening a runtime boundary goes in `extensions`, never in a core property (EXT-3).

## Adding a property

1. Add the entry to `properties.json` under the owning scope, including unit and range.
2. Add the name to `$defs/ParameterTarget.property.enum` in the schema, and any type-specific handling
   to `$defs/FxProcessor` when the property is FX-scoped.
3. Add the semantic rules: the `(scope, property)` pair must be legal, the owner must exist, and the
   property must be legal for the referenced FX type (T030).
4. Regenerate the docs tables (T062); they are derived from `properties.json`.
5. Record the change as a schema decision (`plan.md` §4) and bump the version if the tag is already cut.

## Design decisions

The reasoning behind every non-obvious shape is in `plan.md` §4 (`SD-1`…`SD-23`): start segment,
groups and master FX, `layer.groupId`, `fxId` targeting, the extension namespace, cooldown, edge fades,
scatter, no provenance fields, and codec-agnostic audio paths.
