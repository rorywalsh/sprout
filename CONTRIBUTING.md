# Contributing

## Ground rules

1. **Fixture first.** A behaviour change needs an acceptance criterion (`AC-n` in `spec.md`) and a
   conformance fixture before it needs code. If it cannot be observed in the log, it is not testable.
2. **Cite IDs.** PRs reference the requirement (`TRN-4`), acceptance criterion (`AC-21`) and task
   (`T043`) they implement. Reviewers check the requirement, not just the diff.
3. **One source of truth.** The schema is `schema/audio-bank.schema.json`; the property vocabulary is
   `schema/properties.json`. Docs and code must not restate them by hand.
4. **No generated files.** `dist/`, `*.tsbuildinfo` and rendered fixtures stay out of git.
5. **Schema changes need a decision.** Any change to the wire format requires a new entry in the
   design-decision table (`plan.md` §4) and a schema version bump if the tag is already cut.

## Before opening a PR

```sh
pnpm build
pnpm test
pnpm fixtures:validate
pnpm docs:check
pnpm conformance
pnpm lint
pnpm format:check
```

## Scope

`spec.md` §3 lists what is deliberately out of scope for v1 (3D spatialisation, streaming, zip
bundles, Live Update). `spec.md` §11 applies: a new feature needs a requirement ID, an acceptance
criterion and a schema decision, in that order.

## Style

TypeScript is strict, ESM-only and formatted by Prettier (no semicolons, single quotes, 100 columns).
Markdown is excluded from Prettier so specification tables stay hand-authored.
