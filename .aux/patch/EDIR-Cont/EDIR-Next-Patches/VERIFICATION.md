# Final verification

Base 0f5a2b6568f332831d0c77dd667c26f12c897951.
Final 455e767f47fc4d963be403b5a09e334d0ef4b00b.

Linux x86-64, GCC 14.2, CMake 3.31.6, C++20 and C11.

- Baseline standalone full configuration: 10/10 CTests.
- Follow-up full configuration: 13/13 CTests; reduced shared-library
  core: 10/10 CTests.
- New wire regressions: spec-valid padding exact/canonical, 16,384
  cross-width sampled integer values, exhaustive eight-bit terminal
  combinations, overflow/truncation, known native instruction-length
  and unsupported parcel outcomes. Strict original profile behavior
  remains available.
- 6,144 random byte cases, 3,314 valid constructed encodings,
  3,314 mutated encodings and 384 single-bit container mutations passed
  the deterministic fuzz smoke.
- All 23 ArchML and 23 SimpleISA architecture sources validated.
  771 strict ArchML forms (from 764 source descriptions) and 3,569
  SimpleISA expanded codecs; 760 + 3,569 = 4,329 independent actual
  encoder comparison cases. 14 GNU as/Python AMD64 goldens matched.
  1,740 forward-only DSymspec records remain external.
- Existing Sandstone Python SimpleISA suite: nine tests passed.
  Existing native C++ SimpleISA test: 23 architecture catalogs and
  31 golden encodings passed.
- Direct strict-warning and ASan/UBSan tests for wire codec, stream and
  relocation passed (LeakSanitizer disabled because of ptrace restrictions).
- Actual installed C11 and C++20 consumers exercised the new stream and
  relocation functionality; installed CLI exact/canonical and relocation
  commands returned the expected bytes.
- Both exact pinned gitlinks are mapped. Local git submodule status
  and foreach checks succeeded without initializing submodules.
- Manifest validator confirms the same four pre-existing global schema/
  reference errors and no added EDIR-specific errors or missing paths.
  Remote CI and full monorepo checkout/build were not run.
- Seven earlier implementation patches are already on base master.
  The eight follow-up Git patches replayed serially with git am; the
  aggregate diff applied after git apply --check. All 58 resulting
  changed files and file modes matched exactly. Final git diff --check
  passed and worktree was clean. No push.
