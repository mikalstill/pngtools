# AGENTS.md -- Guidelines for AI Agents Working on pngtools

## Project Summary

pngtools is a small C project (7 source files)
providing four command-line PNG utilities: pnginfo, pngchunks,
pngchunkdesc, and pngcp. It uses libpng for PNG I/O and GNU Autotools
for building. See ARCHITECTURE.md for detailed structure and known
bugs.

## Build Instructions

```bash
aclocal && autoconf && automake --add-missing && autoreconf
./configure
make
```

Dependencies: libpng-dev, libm, docbook-utils (for man pages).

## Testing

Automated tests use Python testtools + stestr:

```bash
# One-time setup
python3 -m venv tests/.venv
tests/.venv/bin/pip install -r test-requirements.txt
tests/.venv/bin/python tests/generate_test_images.py

# Run all tests (requires binaries to be built first)
tests/.venv/bin/stestr run

# Run a specific test module
tests/.venv/bin/stestr run test_pnginfo
```

Tests run the compiled binaries via subprocess and check exit
codes and stdout/stderr content. They use sample PNGs from the
repo root plus generated images in `testdata/`.

When making changes, run the full test suite. If adding new
features or fixing bugs, add corresponding tests.

Pre-commit hooks run actionlint, shellcheck, clang-format,
cppcheck, and the full build-and-test cycle automatically.
Set them up with:

```bash
pip install pre-commit
pre-commit install
```

Or run individual checks manually:
- `scripts/check-format.sh` -- verify formatting
- `scripts/check-format.sh fix` -- auto-format
- `scripts/build-and-test.sh` -- build and test

## Code Style

- C with GNU Autotools conventions
- All source files are formatted with **clang-format** (GNU base
  style). Run `scripts/check-format.sh fix` to auto-format. The
  config is in `.clang-format`.
- **cppcheck** is used for static analysis. New code must pass
  `cppcheck --enable=warning,style` without findings.
- Functions use `snake_case` with tool-name prefixes (e.g.
  `pnginfo_displayfile`)
- Comments are C99 `//` style for inline, `/* */` for block headers
- The build uses `-Wall -Wextra -Werror`: all warnings are errors.
  New code must compile warning-free.

## Key Files

| File              | Purpose                                      |
|-------------------|----------------------------------------------|
| pnginfo.c         | PNG metadata display tool (main tool)        |
| pngchunks.c       | Raw PNG chunk structure lister               |
| pngchunks.h       | Declares pngchunks_walk for fuzz harness     |
| pngchunkdesc.c    | Chunk name case-bit decoder                  |
| pngcp.c           | PNG copy tool entry point                    |
| pngread.c         | PNG reading helper (readimage)               |
| pngwrite.c        | PNG writing helper (writeimage)              |
| inflateraster.c   | Raster bitdepth/channel transformation       |
| pngcp.h           | Header for pngcp helper functions            |
| chunk_meanings.h  | Shared chunk name case-bit meanings table     |
| configure.ac      | Autoconf configuration                       |
| Makefile.am       | Automake build rules                         |
| man/*.sgml.in     | DocBook SGML man page templates               |
| fuzz/             | Coverage-guided libFuzzer harnesses (see fuzz/README.md) |

## Things to Be Careful About

- **This is packaged by Linux distributions.** Changes to command-line
  interfaces, output formats, or exit codes may break downstream
  users and packaging scripts. Preserve existing behaviour unless
  intentionally fixing a bug.

- **Run the test suite before committing.** The pre-commit hook
  does this automatically. If tests fail, fix them before pushing.

- **pngchunks does manual binary parsing.** It does not use libpng
  and instead memory-maps the file and walks chunk headers directly.
  Chunk fields are read a byte at a time through
  `pngchunks_read_be32()` and `memcpy()`. Do not reintroduce a cast
  from the mapped buffer to a struct pointer: PNG chunk boundaries are
  not four byte aligned (the IHDR payload is thirteen bytes), so such a
  cast is an unaligned access, and struct padding does not match the
  wire format either. The parser lives in `pngchunks_walk()` so it can
  be driven from both `main()` and the fuzz harness in
  `fuzz/fuzz_pngchunks.c`. If you change the signature or output,
  update both callers.

- **DocBook man pages live in man/*.sgml.in.** These are templates
  processed by `configure` to substitute `@PACKAGE_VERSION@`. If
  you change a tool's command-line interface or behaviour, update
  the corresponding `.sgml.in` man page template as well.

- **CI runs the full test suite.** The GitHub Actions CI workflow
  builds the project and runs the full test suite. A separate CodeQL
  workflow performs security and quality analysis. PRs must pass
  both CI checks.

- **A coverage-guided fuzzer runs in CI.** `.github/workflows/fuzz.yml`
  runs a 60-second smoke test per target on every PR touching parsing
  code, and a 30-minute run per target nightly. Two targets exist:
  `fuzz_pngchunks` (the manual chunk walker) and `fuzz_pnginfo` (our
  libpng usage). Crashes are uploaded as workflow artifacts. When the
  fuzzer step of a *scheduled* run fails, a `fuzz-failure`-labelled
  GitHub issue is filed (or reused, one per target) so failures are
  noticed even when nobody is watching the Actions tab. The issue
  steps are deliberately gated on that one step rather than on the
  job, so infrastructure failures do not masquerade as fuzz findings.
