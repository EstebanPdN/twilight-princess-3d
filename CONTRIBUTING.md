# Contributing

Twilight Princess 3D is a port for New Nintendo 3DS made independently from upstream
Dusklight. Begin with [Architecture](docs/ARCHITECTURE.md),
[Repository map](docs/REPOSITORY.md) and [Building](docs/BUILDING.md).

## A focused change

1. Create a branch from `main` and describe one concrete problem or improvement.
2. Preserve the original source layout and use the existing platform guards.
3. Update affected documentation and component provenance with the change.
4. Run `check_publication.py`, the tests of the area
   (`run_host_tests.py --only WORD`) and a build. Say which ones you ran.
5. If the change can be seen or felt while playing, say where you looked, and whether it
   was on a console or in an emulator.
6. Open a pull request with the problem, resulting behavior, validation and
   remaining limits. Use short, plain English commit subjects.

Do not reformat the original game code. Do not make a test pass by leaving out what it
checks.

## Tests and reports

Make the inputs of a test inside the test. Game data, saves and dumps do not belong in a
commit or in an issue. [Testing](docs/TESTING.md) shows how to run and add tests, and
[Diagnostics](docs/DIAGNOSTICS.md#reporting-a-problem) what a good report has.

## Licenses and attribution

Keep the copyright and license notices of the original projects. A new dependency needs a
fixed revision and a compatible license. Say when a change was made with the help of an AI
tool, and review it as your own.

## Releases

Releases are published by hand by the maintainer of the project. A merged change ships with
the next one.
