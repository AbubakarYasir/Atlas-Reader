# Atlas Reader documentation

<!-- atlas-status: N7|planned -->

## I want to…

| | Read |
|---|---|
| **Use Atlas** | [Getting started](GETTING_STARTED.md) |
| See what is new | [Change history](../CHANGELOG.md) |
| See what is done and what comes next | [Progress](../CHECKPOINTS.md) |
| Know what Atlas wants to be | [Plan to 2.0](../PLAN.md), then [after 2.0](AFTER_2_0.md) |
| Report a problem or help | [Contributing](../CONTRIBUTING.md) |
| Report a security problem | [Security](../SECURITY.md) |
| Build Atlas from source | [Building](BUILDING.md) |
| Try a version before release (owner) | [N6 review guide](N6_REVIEW.md), the last one |

The pages below are for people who work on Atlas.

## How Atlas is made

Each subject has one page. If two pages disagree, correct the wrong one.

| Page | About |
|---|---|
| [AGENTS.md](../AGENTS.md) | The rules for every change, for people and coding tools |
| [DESIGN.md](DESIGN.md) | Colours, sizes, controls, keyboard, screen readers, right-to-left screens |
| [TERMINOLOGY.md](TERMINOLOGY.md) | The English, Arabic and Urdu words Atlas uses |
| [FOXIT_PARITY.md](FOXIT_PARITY.md) | Foxit's layout and shortcuts, and when each Foxit command comes to Atlas |
| [ARCHITECTURE.md](ARCHITECTURE.md) | The parts of the program and how they work together |
| [DATA_AND_SAFETY.md](DATA_AND_SAFETY.md) | How books, bookmarks and comments are kept, saved, moved and protected |
| [QUALITY.md](QUALITY.md) | Tests, test files and speed limits |
| [WORKFLOW.md](WORKFLOW.md) | Branches, commits, pull requests, versions and releases |
| [DEPENDENCIES.md](DEPENDENCIES.md) | What Atlas is built with, and the licenses |

## Records

- [Decisions](decisions/README.md): the thirteen choices that shape the program, with their reasons.
- [File formats](formats/atlas-bookmarks.md): the bookmarks file, the [comments file](formats/atlas-comments.md) and the [comment types](formats/annotation-types.md).
- [Test evidence](baselines/): what was measured in each stage. The open one is [N6](baselines/N6_INK_ANNOTATIONS_EVIDENCE.md). [N5](baselines/N5_ACCEPTANCE.md) and [N4](baselines/N4_ACCEPTANCE.md) are closed. The [N5 review guide](N5_REVIEW.md) is kept with them.
- [Test PDFs](../tests/fixtures/pdf/README.md): where they come from.
- [Research](research/LIBRERA_READER_STUDY.md): studies of other readers.
- [History](history/README.md): earlier plans, kept unchanged.

## Which page is right

1. The running program and its tests say what works.
2. [CHECKPOINTS.md](../CHECKPOINTS.md) says the order and the status.
3. [PLAN.md](../PLAN.md) says what belongs in Atlas.
4. Each page above decides its own subject, and a decision record binds until another replaces it.

A change to the plan, the release rules, a file format or a main tool goes into its page, the [decision log](../PLAN.md#9-decision-log) or a decision record, and the [change history](../CHANGELOG.md), all in the same commit.
