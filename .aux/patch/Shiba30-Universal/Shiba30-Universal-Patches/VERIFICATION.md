# Verification

- Base: e5bf062de17a6c4658882f8c71520529a0acbc08
- Nine Git commits, 79 changed files, 8,608 insertions and 25 deletions.
- Full Shiba30 configure/build succeeded on Linux x86-64, GCC 14.2, CMake 3.31.6, Perl 5.40.1, libyaml 0.2.5.
- 46/46 CTests completed successfully, including existing C23 suites and new profile, macro, parser, ASDL, IR and CLI tests.
- Native CCAMR and Xtl built; actual Aurocks and NeoTMG adapters, Tria, Firestone and MLVM verified.
- Installed SDK consumed from an independent relocated CMake project; executable ran successfully.
- Installed CLI ran the LanguageX manifest, script-defined semantic model and typed MLVM graph export.
- Both ordered git am and aggregate git apply replayed on clean snapshots of exact base blobs/modes; all 79 changed files matched resulting bytes and modes.
- git diff --check succeeded. No push.
- The full libstone monorepo was not built; these are Shiba30-specific checks.

See ctest.log, final-build.log, installed-cli.json and MANIFEST.tsv.
