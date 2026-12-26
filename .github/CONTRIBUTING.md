# Contributing to Atlas Reader

Thank you for looking. You can help without writing code, too.

## Report a problem

[Open an issue](https://github.com/AbubakarYasir/Atlas-Reader/issues) with:

- what you did, what happened, and what you expected;
- your Atlas version (Help, About Atlas Reader) and Windows version;
- a picture, if it is about how something looks.

Please don't attach private books. For a security problem, follow [SECURITY.md](SECURITY.md).

A wrong or unnatural word in the Arabic or Urdu screens is worth an issue as well. [TERMINOLOGY.md](../docs/TERMINOLOGY.md) lists the words in use.

## Change the code

1. Open an issue first, so that nobody works on something another stage already covers. The stage being built now is on the [progress page](../docs/ROADMAP.md).
2. Read [AGENTS.md](../AGENTS.md). Its rules are for people as well as for coding tools.
3. [Build Atlas](../docs/BUILDING.md) and run the tests.
4. Make a small change with a test that proves it, and update the pages it affects.
5. Before you push, run the checks in [AGENTS.md, section 7](../AGENTS.md#7-before-you-push).

### What a change needs

- **Screens** follow [DESIGN.md](../docs/DESIGN.md): three languages, keyboard, screen reader, 200% size. Look at the result in all of them.
- **Speed** is measured in a Release build.
- **PDF files** are never changed outside the safe save, and tests use copies.
- **Windows code** stays out of the core, and PDF libraries stay behind Atlas's own interfaces.

### Code style

C++23, formatted with the `.clang-format` in the repository. `std::unique_ptr` for ownership, `std::span` and views where they fit, standard types in the core. Exceptions don't cross from one part of the program to another.

### Pull requests

Say which stage it belongs to, what changed, which tests ran, and what it means for speed, safety of PDFs, accessibility and the three languages. Approval by the owner, merging and releasing are separate steps ([WORKFLOW.md](../docs/WORKFLOW.md)).
