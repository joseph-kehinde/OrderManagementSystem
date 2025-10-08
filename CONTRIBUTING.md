# Contributing to Order Management System

Thank you for considering contributing to the Order Management System! This document outlines the process for contributing to the project.

## Code Style

- Follow the [Google C++ Style Guide](https://google.github.io/styleguide/cppguide.html)
- Use `clang-format` for code formatting
- Write meaningful commit messages following the [Conventional Commits](https://www.conventionalcommits.org/) specification
- Keep lines under 100 characters
- Use `#include` guards in header files

## Development Workflow

1. Fork the repository
2. Create a feature branch (`git checkout -b feature/AmazingFeature`)
3. Commit your changes (`git commit -m 'Add some AmazingFeature'`)
4. Push to the branch (`git push origin feature/AmazingFeature`)
5. Open a Pull Request

## Testing

- Write unit tests for new features using Google Test
- Ensure all tests pass before submitting a PR
- Update documentation as needed
- Add benchmarks for performance-critical code

## Pull Request Process

1. Ensure any install or build dependencies are removed before the end of the layer when doing a build
2. Update the README.md with details of changes to the interface
3. Increase the version numbers in any examples and the README.md to the new version that this Pull Request would represent
4. The PR must be reviewed by at least one maintainer before merging

## Reporting Issues

When creating an issue, please include:
- A clear, descriptive title
- Steps to reproduce the issue
- Expected behavior
- Actual behavior
- Environment details (OS, compiler version, etc.)

## Code of Conduct

This project adheres to the [Contributor Covenant](CODE_OF_CONDUCT.md). By participating, you are expected to uphold this code.
