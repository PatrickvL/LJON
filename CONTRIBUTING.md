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
- How it aligns with the LJON v0.1 specification

### Pull Requests

1. Fork the repository
2. Create a feature branch (`git checkout -b feature/amazing-feature`)
3. Make your changes
4. Ensure code compiles without warnings with C++17
5. Test your changes with the example program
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

When making changes:
- Build and run [`ljon_example.cpp`](ljon_example.cpp)
- Verify all 7 examples pass successfully
- Test with various LJON files
- Consider edge cases and error conditions

### Specification Compliance

All changes must comply with the [LJON v0.1 specification](ljon_v0.1_specification.md). The parser should:
- Maintain deterministic parsing
- Preserve line-based semantics
- Support all required type declarations (including type aliases)
- Handle explicit closures correctly
- Properly implement indentation rules
- Support alias definition and reuse

## Development Setup

```bash
git clone https://github.com/patrickvl/LJON.git
cd LJON
mkdir build && cd build
cmake .. -DLJON_BUILD_EXAMPLES=ON
cmake --build .
./ljon_example
```

## Questions?

Feel free to open an issue for any questions about contributing!

## License

By contributing, you agree that your contributions will be licensed under the MIT License.
