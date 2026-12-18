# Contributing to OmaSound

OmaSound uses pull requests and phase gates so behaviour, evidence, and acceptance remain visible.
Matt owns design decisions, hands-on acceptance, and merges.

- `master` is accepted history. Feature work belongs on a named task branch.
- Work only within the agreed task and accepted ADRs ([docs/decisions/](docs/decisions/)).
- Run the applicable checks and report actual output, failures, and limitations.
- Use the PR template; distinguish engineering completion from hands-on approval.
- Agents do not merge without Matt's explicit instruction. Review fixes stay on the same branch; no force-push without authorization.
- Never commit private plans (`PLAN.md`), `local/`, `/build/`, recordings, generated output, or unrelated changes. Do not synchronize private working files between machines implicitly.
- Approval to build locally does not authorize packaging, publication, or contacting others.

## Verification

On an Omarchy system with the baseline Qt 6 / CMake toolchain ([docs/development-baseline.md](docs/development-baseline.md)):

```sh
/usr/lib/qt6/bin/qmllint --unqualified disable src/Main.qml
./bin/test -V
omarchy agent look app --size 1200x800 --keys "Down P" -- ./build/omasound
```

No dependencies are downloaded by these commands. Public contracts and decisions live in `docs/`; machine-specific evidence stays under Git-ignored `local/`.
