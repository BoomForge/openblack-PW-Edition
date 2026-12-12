# PW Remastered development handoff
2026-12-12. Fork: BoomForge/openblack-PW-Edition. Base upstream 744c0febf53b128bebc82ba3782dac7be08ee3e6. Development branch ci-tests/pw1-3.
PW1: native Linux build pending cloud CI. PW2 and PW3: v0.2 source hooks ported from starter kit; previously independent decoder and simulated loader tests passed, actual engine compile/render pending. External PNGs via PW_TEXTURE_ROOT; mesh hexadecimal IDs, terrain LND basename and hexadecimal layer index; no archive modification. Original game assets stay private in Drive.
Next: enable fork Actions if disabled; inspect Linux CI run, fix failures, download runtime artifact, launch against original installed/patched game data and verify texture replacement and deletion rollback. Record actual build/test outcomes before promoting master. PW4 scattered grass follows functional baseline. Do not conflate compile success with gameplay parity.

## Build attempts — 12 Dec 2026
- Run 48950333108: GCC 15 OpenAL Soft standard module failure. Ubuntu 24.04/GCC 14 change resolved this blocker.
- Run 48956290392 (head ffe2c3f): dependency install succeeded, CMake generation failed because PNG::png_static could not resolve ZLIB::ZLIB despite the explicit find_package fix.
- Next attempt: replace libpng with existing stb_image dependency. PNG-only decoder, bounded file/dimensions, RGBA output, preserve original fallback. No engine compilation or gameplay test yet. Check new branch-head Linux workflow, then test/package. No original game files added. Draft PR #1 stays unmerged.

## Verified Linux build — 12 Dec 2026
Run 48957398649, source 47f3e8398baa0dfb88559aa28f75ad9c989bb49c: compile, 9/9 CTest tests, runtime --help, ldd check and artifact upload passed. Artifact BW-PW-linux-x86_64, ID 16610500764, 4922104 bytes, expires 2027-03-12. https://github.com/BoomForge/openblack-PW-Edition/actions/runs/48957398649/artifacts/16610500764 . Separate formatting, packaging, cross-compile and VCPKG workflows failed. Owner acceptance still required: unpack ZIP and tar.gz, run bash play.sh with original game directory, verify Land1, mesh and terrain replacement and deletion rollback. No PW4 or merge until acceptance. Pause build follow-up pending owner test.
