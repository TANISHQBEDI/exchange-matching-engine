# GitHub and Engineering Workflow Guidelines

How this repository is developed, reviewed, secured and released on GitHub. Every practice is drawn from a published industry source. Bracketed tags like **[GH-1]** refer to the [References](#13-references) at the end.

| Section | Topic |
|---|---|
| [1](#1-principles) | Principles |
| [2](#2-branching) | Branching |
| [3](#3-commits) | Commits |
| [4](#4-pull-requests) | Pull requests |
| [5](#5-code-review) | Code review |
| [6](#6-protecting-main) | Protecting `main` |
| [7](#7-ci-and-github-actions-security) | CI and GitHub Actions security |
| [8](#8-supply-chain-security) | Supply-chain security |
| [9](#9-versioning-and-releases) | Versioning and releases |
| [10](#10-community-health-files) | Community health files |
| [11](#11-repository-settings-checklist) | Repository settings checklist |
| [12](#12-implementation-status) | What this repository implements |
| [13](#13-references) | References |

---

## 1. Principles

1. **`main` is always releasable.** Every commit on `main` builds, passes all tests and could be tagged. **[GH-1] [DORA-1]**
2. **Small, frequent changes.** Small batches are easier to review, test and revert, and correlate with higher delivery performance. **[DORA-2] [GOOG-2]**
3. **Automate every rule you can.** Formatting, linting, tests, security scanning and commit-message format are enforced by CI, not by memory. **[OSSF-3]**
4. **Least privilege everywhere.** People, tokens and workflows get only the access they need. **[GH-4] [GH-5]**
5. **Everything is traceable.** Each change on `main` links back to a PR, which links to its reason (issue, spec section or ADR).

## 2. Branching

**Model:** GitHub flow / trunk-based development: one long-lived branch (`main`) and short-lived feature branches merged through pull requests. **[GH-1] [TBD] [DORA-1]**

| Rule | Source |
|---|---|
| Branch from the latest `main`. Merge back through a PR. Never commit directly to `main`. | [GH-1] |
| Keep branches short-lived (ideally under a day or two). Rebase or merge `main` in often. | [DORA-1] [TBD] |
| Keep few branches active at once. DORA's guidance is three or fewer. | [DORA-1] |
| Delete the branch after merging. GitHub can do this automatically. | [GH-1] |

**Naming:** `<type>/<short-description>`, where `type` matches the Conventional Commits types:

```
feat/order-book-gtc
fix/fok-partial-fill
perf/intrusive-order-list
docs/adr-0004-price-levels
ci/codeql-workflow
```

Large features are split into several small PRs. If needed, unfinished code can live behind a disabled code path rather than on a long-running branch. **[TBD] [DORA-1]**

## 3. Commits

### 3.1 Message format

Commit messages follow **Conventional Commits 1.0.0** **[CC]**. Everything else about the message follows Chris Beams' widely cited rules **[BEAMS]**:

```
<type>(<optional scope>): <imperative summary, ≤ 50 chars, no period>
                                                    ← blank line
<body: what changed and *why*, wrapped at 72 columns>
                                                    ← blank line
<footers: Refs: #12, BREAKING CHANGE: ..., Co-authored-by: ...>
```

Example:

```
fix(order-book): keep time priority on quantity-only modify

A modify that reduced quantity at the same price re-inserted the order at
the back of the queue. SPEC §5.2 requires it to keep its priority.

Refs: #42
```

| Type | Meaning | SemVer effect **[SEMVER]** |
|---|---|---|
| `feat` | New functionality | minor |
| `fix` | Bug fix | patch |
| `perf` | Performance improvement | patch |
| `refactor` | No behaviour change | none |
| `test`, `docs`, `build`, `ci`, `chore` | Supporting changes | none |
| `!` after the type, or a `BREAKING CHANGE:` footer | Incompatible change | major |

> Conventional Commits uses a lowercase description after the type. Where it conflicts with Beams' "capitalize the subject", Conventional Commits wins.

### 3.2 Commit hygiene

| Rule | Source |
|---|---|
| One logical change per commit. A commit should build and pass tests on its own. | [BEAMS] [GOOG-2] |
| Never commit secrets, credentials, build output or large binaries. Push protection blocks known secret formats. | [GH-9] [OSSF-3] |
| **Sign commits** (SSH or GPG) so GitHub shows them as *Verified*. | [GH-11] |

## 4. Pull requests

| Rule | Source |
|---|---|
| **Keep PRs small.** Around 100 changed lines is reasonable, and around 1,000 is usually too large to review well. | [GOOG-2] |
| One purpose per PR. Don't mix a refactor with a behaviour change. | [GOOG-2] |
| Fill in the PR template: *what*, *why*, *how tested*, *benchmark impact*. | [GH-13] |
| **The PR title is a Conventional Commit** (checked by the `pr-title` workflow), because with squash merging it becomes the commit message on `main`. | [CC] [GH-12] |
| Open as a **draft** early for feedback. Mark it ready when CI is green. | [GH-1] |
| Review your own diff on GitHub before requesting review. | [GOOG-1] |
| Resolve every review conversation before merging. | [GH-2] |

**Merge strategy:** squash merge only. Each PR becomes exactly one commit on `main`, giving a linear history where every commit is a reviewed, CI-tested unit. That keeps `git bisect` and `git revert` simple. **[GH-12]**

## 5. Code review

Based on Google's published engineering practices **[GOOG-1]**:

- **The standard:** approve once a change *definitely improves the overall health of the codebase*, even if it isn't perfect. Don't block on personal preference.
- **What to look at, in order:** design → functionality (including edge cases and concurrency) → complexity → tests → naming → comments → style → documentation.
- **Style is not a review topic.** clang-format and clang-tidy are the authority (see [CODING_STANDARDS.md](CODING_STANDARDS.md)).
- **Label comment severity:** prefix optional suggestions with `Nit:` or `Optional:`, so the author knows what blocks the merge.
- **Respond quickly.** Fast review is a large part of keeping changes small.

**Solo-maintainer adaptation:** GitHub doesn't allow approving your own PR, so required approvals are set to **0**. The review step is then made up of:

1. a self-review of the full diff on GitHub,
2. all automated checks (CI, CodeQL, PR title),
3. CODEOWNERS, so future collaborators are pulled into reviews automatically. **[GH-3]**

## 6. Protecting `main`

Use a **repository ruleset** targeting the default branch. Rulesets are GitHub's current mechanism and supersede classic branch protection rules. **[GH-2]**

| Rule | Setting | Why |
|---|---|---|
| Restrict deletions | on | `main` can't be deleted. |
| Block force pushes | on | History on `main` is immutable. |
| Require a pull request before merging | on, 0 approvals (solo) / 1+ (team) | Every change goes through review and CI. **[GOOG-1]** |
| Dismiss stale approvals on new commits | on (team) | An approval applies to the code that was reviewed. |
| Require review from Code Owners | on (team) | **[GH-3]** |
| Require conversation resolution | on | No unaddressed review comments. |
| Require status checks to pass | on: all `CI` jobs, `CodeQL`, `PR title` | **[OSSF-1]** (Branch-Protection, CI-Tests) |
| Require branches to be up to date before merging | on | Checks ran against the code that will actually land. |
| Require linear history | on | Matches the squash-only merge strategy. |
| Require signed commits | recommended | **[GH-11]** |

## 7. CI and GitHub Actions security

Based on GitHub's *Secure use reference* **[GH-4]** and OpenSSF Scorecard **[OSSF-1]**:

| Practice | Implemented in this repo |
|---|---|
| **Least-privilege `GITHUB_TOKEN`:** a top-level `permissions: contents: read`. Jobs request extra scopes only when needed (for example `security-events: write` for CodeQL). **[GH-5]** | ✅ every workflow |
| **Pin third-party actions to a full commit SHA**, with the version as a comment. Tags can be moved by whoever controls the action repo, but a SHA cannot. **[GH-4] [OSSF-1]** (Pinned-Dependencies) | ✅ |
| Keep pinned SHAs current with **Dependabot**. **[GH-7]** | ✅ `.github/dependabot.yml` |
| **`persist-credentials: false`** on checkout, so the token isn't left in `.git/config` for later steps. **[OSSF-1]** | ✅ |
| **Never use `pull_request_target` with a checkout of PR code.** It runs untrusted code with write access. **[GH-4] [OSSF-1]** (Dangerous-Workflow) | ✅ not used |
| Don't interpolate untrusted input (`${{ github.event.pull_request.title }}` etc.) directly into `run:` scripts (script injection). Pass it through `env:` instead. **[GH-4]** | ✅ |
| Secrets live only in GitHub Secrets / environments, never in code or logs. **[GH-4]** | ✅ (none needed yet) |
| `concurrency` groups cancel superseded runs. | ✅ |
| Default workflow permissions in repo settings are set to **read-only**. **[GH-5]** | ⚙️ setting, see §11 |

## 8. Supply-chain security

| Practice | Tool | Source | Status |
|---|---|---|---|
| Static application security testing (SAST) | **CodeQL** (`security-and-quality` queries) | [GH-8] [OSSF-1] (SAST) | ✅ `codeql.yml` |
| Supply-chain posture scoring | **OpenSSF Scorecard** | [OSSF-1] | ✅ `scorecard.yml` |
| Dependency updates | **Dependabot** version updates | [GH-7] [OSSF-1] (Dependency-Update-Tool) | ✅ |
| Dependency vulnerability alerts | **Dependabot alerts** | [GH-7] | ⚙️ setting |
| Leaked-secret prevention | **Secret scanning + push protection** | [GH-9] | ⚙️ setting |
| Pinned C++ dependencies | vcpkg `builtin-baseline` | [OSSF-3] | ✅ `vcpkg.json` |
| Fuzzing of input parsers | libFuzzer | [OSSF-1] (Fuzzing) | 📅 Phase 1–2 (SPEC §13) |
| Build provenance for releases | **Artifact attestations** (SLSA provenance) | [GH-14] [SLSA] | 📅 Phase 6 release workflow |
| Self-assessment | **OpenSSF Best Practices Badge** | [OSSF-2] | 📅 apply after v1.0 |

> **CodeQL note:** code scanning is free for public repositories. Private repositories need GitHub Code Security (paid). Make the repo public, or the CodeQL job will fail on upload. **[GH-8]**

## 9. Versioning and releases

| Practice | Source |
|---|---|
| **Semantic Versioning 2.0.0:** `MAJOR.MINOR.PATCH`. `0.y.z` means the API is not yet stable. | [SEMVER] |
| The single source of the version is `project(... VERSION x.y.z)` in `CMakeLists.txt`. | SPEC §12.3 |
| Release = annotated git tag `vX.Y.Z` on `main` → release workflow → GitHub Release with binaries and notes. | [GH-6] |
| **CHANGELOG.md** in *Keep a Changelog* format, written for humans, grouped by Added / Changed / Fixed / Removed / Security. | [KAC] |
| GitHub's auto-generated release notes supplement the changelog. | [GH-15] |
| Release artifacts carry provenance attestations. | [GH-14] [SLSA] |

## 10. Community health files

GitHub recognises these files and surfaces them in the UI (the repository's *Community Standards* page). **[GH-10]**

| File | Purpose | Status |
|---|---|---|
| `README.md` | What, why, how to start | ✅ |
| `LICENSE` | Legal terms (MIT) | ✅ |
| `CONTRIBUTING.md` | Dev setup and workflow | ✅ |
| `CODE_OF_CONDUCT.md` | Contributor Covenant 2.1 **[CCOV]** | ✅ |
| `SECURITY.md` | How to report vulnerabilities privately **[GH-16]** | ✅ |
| `.github/CODEOWNERS` | Automatic review requests **[GH-3]** | ✅ (set your username) |
| `.github/ISSUE_TEMPLATE/*.yml` | Structured issue forms **[GH-13]** | ✅ |
| `.github/pull_request_template.md` | PR description structure | ✅ |

## 11. Repository settings checklist

These can't be stored in the repository and must be set once in the GitHub UI. ⚙️ in the tables above refers to this list.

**Settings → General**
- [ ] Description, website and topics (`cpp`, `cpp20`, `matching-engine`, `order-book`, `low-latency`, `trading`)
- [ ] Pull Requests: **allow squash merging only**. Default commit message: *pull request title and description*.
- [ ] **Automatically delete head branches**
- [ ] Always suggest updating pull request branches

**Settings → Rules → Rulesets → New branch ruleset** (target: default branch)
- [ ] Configure as in [§6](#6-protecting-main)

**Settings → Actions → General**
- [ ] Workflow permissions: **Read repository contents** (read-only default) **[GH-5]**
- [ ] Require approval for workflows from first-time outside contributors

**Settings → Code security** (Advanced Security)
- [ ] Dependency graph, **Dependabot alerts**, Dependabot security updates **[GH-7]**
- [ ] **Secret scanning** and **push protection** **[GH-9]**
- [ ] **Private vulnerability reporting** **[GH-16]**
- [ ] Code scanning: use the *advanced* setup (the committed `codeql.yml`), not *default* setup

**Your account**
- [ ] Two-factor authentication enabled
- [ ] SSH or GPG signing key added, with `git config commit.gpgsign true` **[GH-11]**

## 12. Implementation status

| Area | File(s) |
|---|---|
| CI (format, lint, build matrix, tests, sanitizers) | `.github/workflows/ci.yml` |
| SAST | `.github/workflows/codeql.yml` |
| Supply-chain scoring | `.github/workflows/scorecard.yml` |
| PR-title linting | `.github/workflows/pr-title.yml` |
| Dependency updates | `.github/dependabot.yml` |
| Ownership | `.github/CODEOWNERS` |
| Templates | `.github/ISSUE_TEMPLATE/`, `.github/pull_request_template.md` |
| Policies | `SECURITY.md`, `CODE_OF_CONDUCT.md`, `CONTRIBUTING.md`, `LICENSE` |
| Local enforcement | `.pre-commit-config.yaml`, `.clang-format`, `.clang-tidy`, `.editorconfig` |

## 13. References

**GitHub documentation**

| Tag | Source |
|---|---|
| GH-1 | [GitHub flow](https://docs.github.com/en/get-started/using-github/github-flow) |
| GH-2 | [About rulesets](https://docs.github.com/en/repositories/configuring-branches-and-merges-in-your-repository/managing-rulesets/about-rulesets) · [About protected branches](https://docs.github.com/en/repositories/configuring-branches-and-merges-in-your-repository/managing-protected-branches/about-protected-branches) |
| GH-3 | [About code owners](https://docs.github.com/en/repositories/managing-your-repositorys-settings-and-features/customizing-your-repository/about-code-owners) |
| GH-4 | [Secure use reference (GitHub Actions security hardening)](https://docs.github.com/en/actions/reference/security/secure-use) |
| GH-5 | [Use GITHUB_TOKEN for authentication in workflows](https://docs.github.com/en/actions/tutorials/authenticate-with-github_token) |
| GH-6 | [About releases](https://docs.github.com/en/repositories/releasing-projects-on-github/about-releases) |
| GH-7 | [Dependabot version updates](https://docs.github.com/en/code-security/concepts/supply-chain-security/dependabot-version-updates) |
| GH-8 | [CodeQL code scanning](https://docs.github.com/en/code-security/concepts/code-scanning/codeql/codeql-code-scanning) |
| GH-9 | [Push protection](https://docs.github.com/en/code-security/concepts/secret-security/push-protection) |
| GH-10 | [Creating a default community health file](https://docs.github.com/en/communities/setting-up-your-project-for-healthy-contributions/creating-a-default-community-health-file) |
| GH-11 | [About commit signature verification](https://docs.github.com/en/authentication/managing-commit-signature-verification/about-commit-signature-verification) |
| GH-12 | [About merge methods on GitHub](https://docs.github.com/en/repositories/configuring-branches-and-merges-in-your-repository/configuring-pull-request-merges/about-merge-methods-on-github) |
| GH-13 | [Syntax for issue forms](https://docs.github.com/en/communities/using-templates-to-encourage-useful-issues-and-pull-requests/syntax-for-issue-forms) |
| GH-14 | [Using artifact attestations](https://docs.github.com/en/actions/how-tos/secure-your-work/use-artifact-attestations/use-artifact-attestations) |
| GH-15 | [Automatically generated release notes](https://docs.github.com/en/repositories/releasing-projects-on-github/automatically-generated-release-notes) |
| GH-16 | [Adding a security policy](https://docs.github.com/en/code-security/how-tos/report-and-fix-vulnerabilities/configure-vulnerability-reporting/add-security-policy) · [Configuring private vulnerability reporting](https://docs.github.com/en/code-security/how-tos/report-and-fix-vulnerabilities/configure-vulnerability-reporting/configure-for-a-repository) |

**Open Source Security Foundation (OpenSSF, Linux Foundation)**

| Tag | Source |
|---|---|
| OSSF-1 | [OpenSSF Scorecard: checks documentation](https://github.com/ossf/scorecard/blob/main/docs/checks.md) |
| OSSF-2 | [OpenSSF Best Practices Badge criteria](https://www.bestpractices.dev/en/criteria/0) |
| OSSF-3 | [Concise Guide for Developing More Secure Software](https://best.openssf.org/Concise-Guide-for-Developing-More-Secure-Software) |
| SLSA | [SLSA v1.0: security levels](https://slsa.dev/spec/v1.0/levels) |

**Engineering practice**

| Tag | Source |
|---|---|
| GOOG-1 | [Google Engineering Practices: code review](https://google.github.io/eng-practices/review/) |
| GOOG-2 | [Google Engineering Practices: small CLs](https://google.github.io/eng-practices/review/developer/small-cls.html) |
| DORA-1 | [DORA: trunk-based development](https://dora.dev/capabilities/trunk-based-development/) |
| DORA-2 | [DORA: working in small batches](https://dora.dev/capabilities/working-in-small-batches/) |
| TBD | [trunkbaseddevelopment.com](https://trunkbaseddevelopment.com/) |

**Conventions and specifications**

| Tag | Source |
|---|---|
| CC | [Conventional Commits 1.0.0](https://www.conventionalcommits.org/en/v1.0.0/) |
| BEAMS | [Chris Beams: How to Write a Git Commit Message](https://cbea.ms/git-commit/) |
| SEMVER | [Semantic Versioning 2.0.0](https://semver.org/spec/v2.0.0.html) |
| KAC | [Keep a Changelog 1.1.0](https://keepachangelog.com/en/1.1.0/) |
| CCOV | [Contributor Covenant](https://www.contributor-covenant.org/) |
