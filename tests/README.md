# Tests

## Firmware helpers

Needs the Xcode command line tools. No libraries.

```bash
clang++ -std=c++17 -Wall -Wextra -O2 \
  -o /tmp/host_tests firmware/test/host_tests.cpp && /tmp/host_tests
```

Expected: `ALL HOST TESTS PASSED`.

## Database

Needs Node 18 or newer. The first run installs the in-memory Postgres package.

```bash
cd tests/sql
npm install
npm test
```

Expected: `ALL SQL TESTS PASSED`.

## Apps Script logic

Needs Node 18 or newer. No install.

```bash
node tests/apps_script/logic.mjs
```

Expected: `ALL SCRIPT TESTS PASSED`.
