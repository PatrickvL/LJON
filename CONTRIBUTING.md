# Contributing to LJON

Thank you for considering contributing to LJON!

## How to Contribute

### Reporting Bugs

If you find a bug, please create an issue with:
- A clear description of the problem
- Steps to reproduce
- Expected vs actual behavior
- Your environment (OS, compiler, C++ version)
- A minimal LJON example that demonstrates the issue

### Suggesting Enhancements

Feature requests are welcome! Please create an issue describing:
- The enhancement you'd like to see
- Why it would be useful
- How it fits the [LJON v0.3 specification](ljon_v0.3_specification.md) and the [versioning policy](CHANGELOG.md)

### Pull Requests

1. Fork the repository
2. Create a feature branch (`git checkout -b feature/amazing-feature`)
3. Make your changes
4. Ensure code compiles without warnings with C++17
5. Add tests for your change (see Testing below) and run the suites
6. Commit your changes (`git commit -m 'Add amazing feature'`)
7. Push to your branch (`git push origin feature/amazing-feature`)
8. Open a Pull Request

### Code Style

- Follow existing code style and conventions
- Use meaningful variable and function names
- Add comments for complex logic
- Keep the C++ library header-only (single `ljon_parser.h` file) and C++17
- Keep the Python and TypeScript implementations single-module
- Avoid adding external dependencies

### Testing

- A change to what the format accepts, rejects or writes adds cases to the conformance fixtures in [`tests/fixtures/`](tests/fixtures/README.md): an accepted and a rejected input (with the expected line), or a JSON value with its canonical text. All three implementations must pass them.
- A change to the C++ API (event reader, writers, formatter, value model) adds a test to [`tests/ljon_tests.cpp`](tests/ljon_tests.cpp).
- A bug fix adds the input that showed the bug.
- Anything a reader accepts must survive a write and re-read unchanged.

CI runs the C++ suites with GCC, Clang, sanitizers, macOS and MSVC, and the fixtures with Python and Node.

### Specification Compliance

The [specification](ljon_v0.3_specification.md) is the authority. A change to the format updates the specification, the fixtures, all three implementations and [CHANGELOG.md](CHANGELOG.md) together, and follows the versioning policy there. Every reader must:
- Reject every input the specification does not allow, with a line number
- Never repair, truncate or skip input

The C++ reader must also stay line-driven and non-recursive.

## Development Setup

```bash
git clone https://github.com/PatrickvL/LJON.git
cd LJON
mkdir build && cd build
cmake .. -DLJON_BUILD_EXAMPLES=ON
cmake --build .
ctest --output-on-failure
./ljon_example ../example.ljon
cd ..
python3 python/test_fixtures.py
node typescript/test_fixtures.ts
```

## Questions?

Feel free to open an issue for any questions about contributing!

## License

By contributing, you agree that your contributions will be licensed under the MIT License.
