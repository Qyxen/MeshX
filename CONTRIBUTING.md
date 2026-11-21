# Contributing to cad2dagmc

Thank you for contributing to `cad2dagmc`.

## Guiding Principles
1. **Always keep it simple (coding style, not algorithms)**: write plain, readable C++20 and Python. Prefer simple structs and free functions over deep class hierarchies or heavy template tricks.
2. **File size**: keep every `.hpp` and `.cpp` file at or under 500 lines.
3. **SPDX headers**: include `// SPDX-License-Identifier: BSD-3-Clause` at the top of C++ files and `# SPDX-License-Identifier: BSD-3-Clause` at the top of Python/CMake files.
4. **Tests**: every feature or bug fix includes unit tests and, where applicable, a degenerate/robustness test.
5. **Hygiene**: run `python3 tools/check_repo_hygiene.py` and `ctest --preset dev --output-on-failure` before opening a pull request.
