# Tests that run on a computer

Each `*_test.cpp` is a small program compiled together with the source it checks. Files such
as `host_primitives.cpp` stand in for the services of the console.

Run them from the root of the repository:

```sh
python3 Tools/3ds/run_host_tests.py --only NAME
```

A fixture that is one file is started by the runner itself (`SINGLE` and `FIXTURES` in
[`run_host_tests.py`](../../../../Tools/3ds/run_host_tests.py)). The others have a script of
their own, `Tools/3ds/test_NAME.py`, which also prepares their inputs and plants faults.

To add one, write `NAME_test.cpp`, return a value other than 0 when a check fails, and add
its name to the runner. Make its inputs inside the test: no file of a real game, no save and
no dump belongs here.

[Testing](../../../../docs/TESTING.md) says what these tests can show and what only a console
can.
