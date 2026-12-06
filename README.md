# Exchange Matching Engine

[![CI](https://github.com/TANISHQBEDI/exchange-matching-engine/actions/workflows/ci.yml/badge.svg)](https://github.com/TANISHQBEDI/exchange-matching-engine/actions/workflows/ci.yml)
![C++20](https://img.shields.io/badge/C%2B%2B-20-blue.svg)
![License: MIT](https://img.shields.io/badge/license-MIT-green.svg)

A low-latency, deterministic **limit order book and matching engine** written in modern C++, the core component of every stock exchange.

> **Status: in development (Phase 0: project setup).** See the [roadmap](docs/SPEC.md#14-roadmap).

## Highlights

- **Price-time priority matching** for limit and market orders, with GTC / IOC / FOK and cancel / modify
- **Deterministic:** replaying the same input produces byte-identical output, every run
- **Fast:** targets ≥ 1M operations/second on one core, p99 latency < 10 µs, zero heap allocation on the hot path
- **Verified:** golden scenario tests, differential testing against a reference model, invariant auditing, sanitizers in CI
- **Accessible:** CLI, C++ library, and an HTTP/WebSocket server with a browser UI, shipped as a Docker image

## Documentation

| Document | Contents |
|---|---|
| [Specification](docs/SPEC.md) | Requirements, formats, architecture, roadmap. Start here. |
| [Coding Standards](docs/CODING_STANDARDS.md) | C++ Core Guidelines adoption, naming, formatting |
| [Architecture Decisions](docs/adr/) | Why the system is built the way it is |
| [GitHub Guidelines](docs/GITHUB_GUIDELINES.md) | Branching, commits, PRs, review, CI security, releases |
| [Contributing](CONTRIBUTING.md) | Development setup, build, test and workflow |

## Quick start (developers)

Prerequisites: a C++20 compiler, CMake ≥ 3.25, Ninja and [vcpkg](https://github.com/microsoft/vcpkg) with `VCPKG_ROOT` set. See [CONTRIBUTING.md](CONTRIBUTING.md) for full setup.

```bash
cmake --workflow --preset debug   # configure, build and run tests
```

## License

[MIT](LICENSE). Security issues: see [SECURITY.md](SECURITY.md).
