# Working on flocc

These instructions apply to the entire repository.

flocc is a C++11 command-line tool for counting code, comments, and blank
lines in filesystem trees or Git revisions. It prints a summary table or
writes detailed JSON statistics.

## Project structure

- `flocc.cc`: command-line parsing, filesystem and Git traversal, counting
  pipeline, duplicate accounting, timing, and summary output.
- `classifier.cc` / `classifier.h`: file classification, language names,
  ignored extensions, and reporting of unknown extensions.
- `counters.cc` / `counters.h`: language-specific scanners and per-file
  counting results.
- `counting.cc` / `counting.h`: counting work items, file reading, scanner
  dispatch, and content digests.
- `count_pool.cc` / `count_pool.h`: bounded worker pool, batched work
  submission, and completion collection.
- `md4.cc` / `md4.h`: MD4 hashing used for duplicate detection.
- `filetree.cc` / `filetree.h`: aggregation into a directory tree and
  detailed JSON serialization.
- `terminal_style.cc` / `terminal_style.h`: terminfo-based summary colors
  and attributes, with plain output when styling is unavailable or disabled.
- `Makefile`: compilation, man page generation, installation, and checks.
- `gen-version-h.sh`: generates `version.h` from the Makefile release.
- `README.md`: usage, build dependencies, and behavior overview.
- `flocc.pod`: source for the generated `flocc.1` manual page.
- `jsonicer.py`: helper for formatting JSON output.
- `tests/`: C++ counter, pool, and pipeline checks; Python filesystem, Git,
  and terminal-output checks. `reference_counter.h` is the frozen scalar
  scanner used for differential testing. `benchmark.py` compares a baseline
  binary with the current build.

Traversal, Git object access, result collection, and duplicate accounting
run on the main thread. Workers read and count file contents. Preserve
these ownership boundaries when changing the pipeline.

## Building and checking

- Build with `make`. The build uses g++, pthreads, libstdc++fs, libgit2,
  terminfo (`-ltinfo`), and `pod2man`.
- Run `make check` for code or build changes. It runs the C++ checks and
  Python integration and output checks; Python 3 and Git are required.
- Run `git diff --check` before committing any change.
- Edit `flocc.pod` and the Makefile release value rather than generated
  `flocc.1` or `version.h`. Keep generated binaries, objects, and dependency
  files out of commits.
- Follow the surrounding code's formatting and retain C++11 compatibility.

## Commit rules

- Keep commits small and self-contained. Each commit must implement one
  logical change. Separate unrelated fixes, refactoring, and formatting.
- Maintain bisectability: every commit must build and pass the relevant
  checks independently, with no known regressions or reliance on a later
  commit to restore correctness.
- Include the code, build updates, regression coverage, and documentation
  needed for that logical change in the same commit. Put prerequisites
  before their users and validate intermediate commits in a series.
- Use a concise, imperative subject, following the existing
  `flocc: Describe the change` style for code changes. Keep the subject
  within 72 characters and omit a trailing period.
- Separate the subject and body with a blank line. Explain the concrete
  problem, resulting behavior, and any relevant rationale or validation.
- Hard-wrap body prose at 72 columns, matching recent commits. Preserve
  complete URLs and trailers rather than splitting them across lines.
- Every commit must have a `Signed-off-by: Name <email>` trailer, separated
  from the body by a blank line. Use `git commit --signoff` (or `-s`) with
  the configured committer identity.

Example commit message:

```text
flocc: Match summary table rules to column widths

Use heavy horizontal rules around the summary header and totals.
Derive their length from the column widths to keep the table aligned.

Check rule placement and alignment in colored and plain output.

Signed-off-by: Your Name <you@example.com>
```
