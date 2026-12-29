# Comments

The comment rules, adopted from eacp's `Docs/Comments.md`. Code documents itself through names. A comment is the exception, and it says what the code cannot.

## Delete

- Restating the name or signature (`// Returns the width`).
- Narrating the steps of a function body.
- Explaining C++, the standard library or a platform or plugin SDK in general.
- History: "used to", "now", "previously", "new", "changed to".
- Why something was done: rationale, workarounds, choices that look odd. Rationale that protects a hard rule or an invariant (include order, shipped identities, allocation-free or no-throw paths, a CMake choice) is not dropped: move it to `Docs/Invariants.md` (the section for that area) or `Docs/Build.md`.
- Notes to maintainers ("keep in step with", "don't change this"). If the note guards an invariant, it moves the same way.
- Private implementation detail in a public header.
- Section banners and dividers.

## Rename instead

When a comment explains a variable, a block or a number, give that thing a name: extract a function, name a constant, or introduce a type. Then delete the comment.

## Keep, in one or two lines

Only what helps a user of the code call it correctly: thread affinity (audio, MIDI, message or recovery thread), which thread a callback runs on, lifetime and ownership, MRC retain/release, units, reentrancy, call order ("before `X`").

## Headers

At most one line above a class or a public function, and only where the name and signature leave a question open. No paragraphs above a class.

## Move

How a subsystem fits together and usage walkthroughs go in a `README.md` next to the module, or in the matching file under `Docs/`, not in source. Docs are for users too: no history. Rationale belongs in docs only where it protects an invariant, as above.

Leave a pointer in the source only when a reader would not otherwise find it.
