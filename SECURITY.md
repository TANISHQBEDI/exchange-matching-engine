# Security Policy

## Supported versions

Only the latest release receives security fixes while the project is pre-1.0.

| Version | Supported |
|---|---|
| latest `main` / latest release | ✅ |
| older | ❌ |

## Reporting a vulnerability

**Please do not open a public issue for security vulnerabilities.**

Report privately via GitHub: **Security → Report a vulnerability** on this repository ([private vulnerability reporting](https://docs.github.com/en/code-security/how-tos/report-and-fix-vulnerabilities/configure-vulnerability-reporting/configure-for-a-repository)).

Please include:

- affected version or commit,
- a minimal input (orders file, config or API request) that reproduces the issue,
- the impact you observed (crash, memory corruption, incorrect matching, denial of service).

You can expect an acknowledgement within 7 days. Fixes are released as a patch version and credited in the changelog, unless you prefer to remain anonymous.

## Scope

In scope: memory-safety bugs, crashes on malformed input (CSV, binary, JSON/HTTP), and anything that lets one client affect another client's orders.

Out of scope: denial of service of `matching_engine_server` from a trusted local network (server mode has no authentication by design, see SPEC §3).
