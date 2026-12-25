# time_utils (time_utils.h, time_utils.cpp)

Converts between `system_clock::time_point` and the ISO 8601 UTC strings the GitHub API uses, such as `2026-12-05T13:20:09Z`.

## Design

- **`fromIsoUtc` uses `timegm`, not `mktime`.** The parsed fields are in UTC, and `mktime` would read them as local time.
- **`toIsoUtc` uses `gmtime_r`** so the output is UTC rather than local time. `gmtime_r` is POSIX. On Windows the equivalent is `gmtime_s`.
- `fromIsoUtc` accepts only the exact format, which must end in `Z` with nothing after it. Anything else returns `nullopt`.
