# Contributing to LJON Parser

Thank you for considering contributing to the LJON Parser project!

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
- How it aligns with the LJON v0.2 specification

### Pull Requests

1. Fork the repository
2. Create a feature branch (`git checkout -b feature/amazing-feature`)
3. Make your changes
4. Ensure code compiles without warnings with C++17
5. Add tests for your change to `tests/ljon_tests.cpp` and run the suite
6. Commit your changes (`git commit -m 'Add amazing feature'`)
7. Push to your branch (`git push origin feature/amazing-feature`)
8. Open a Pull Request

### Code Style

- Follow existing code style and conventions
- Use meaningful variable and function names
- Add comments for complex logic
- Keep header-only design (single `ljon_parser.h` file)
- Maintain C++17 compatibility
- Avoid adding external dependencies

### Testing

Every change needs a test in [`tests/ljon_tests.cpp`](tests/ljon_tests.cpp):
- A bug fix adds the input that showed the bug
- A new rule adds both an accepted and a rejected input, with the expected line and message
- Anything the reader accepts must survive a write and re-read unchanged

Run the suite with `ctest` (see below). CI runs it with GCC, Clang, sanitizers, macOS and MSVC.

### Specification Compliance

All changes must comply with the [LJON v0.2 specification](ljon_v0.2_specification.md). A change to the format itself updates the specification, the tests and the implementation together. The parser must:
- Reject every input the specification does not allow, with a line number
- Never repair, truncate or skip input
- Stay line-driven and non-recursive

## Development Setup

```bash
git clone https://github.com/PatrickvL/LJON.git
cd LJON
mkdir build && cd build
cmake .. -DLJON_BUILD_EXAMPLES=ON
cmake --build .
ctest --output-on-failure
./ljon_example
```

## Questions?

Feel free to open an issue for any questions about contributing!

## License

By contributing, you agree that your contributions will be licensed under the MIT License.
