# File-backed B+ tree

Entries are ordered lexicographically by the full index string and then by the
signed integer value. Leaves contain the entries and are linked for range scans;
internal pages contain separating keys and child page IDs. Searches descend by
upper bound, and find starts at `(index, INT_MIN)` before scanning matching leaves.

Each page holds at most 52 keys. Inserts split overflowing pages and may create a
new root. Deletes borrow from siblings or merge underfull pages, and collapse an
empty internal root. Separators remain valid lower fences even when the original
entry supplying a separator is deleted. Duplicate inserts and absent deletes are
no-ops. Freed pages are recycled through a persistent free list.

The single `storage.db` file contains a header and fixed 4096-byte page slots.
An 8192-page LRU cache bounds memory to approximately 33 MiB plus cache metadata.
Dirty pages and the root/free-list header are written on normal process exit, so
later invocations continue from the existing database. Updates and tree descent
cost O(log N) page accesses; finding k results adds O(1 + k / 26) leaf accesses.

Build with `cmake -S . -B build && cmake --build build`; the judge's in-source
build produces the required root-level `code` executable. Run local differential
tests with `python3 tests/test_database.py build/code`.

Local validation includes randomized updates against a Python set model,
multiple process restarts, splits at multiple tree levels, complete deletion,
page reuse, duplicate insertions, missing deletions, 64-byte strings, and both
signed integer extremes. The same suite passed AddressSanitizer and
UndefinedBehaviorSanitizer.
