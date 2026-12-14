# PW Edition — Development roadmap
Updated 14 December 2026. Authority for current release status: HANDOFF.md. Status vocabulary: Verified CI, Owner accepted, In progress, Blocked, Planned. A green build is not owner acceptance. Work in dependency order unless owner explicitly changes priorities. IDs below are new handoff tracking IDs, not a rewrite of historical PW/P milestone numbers.

## R00 — Latest release acceptance and regression closure (NEXT; Verified CI, owner pending)
Baseline build 49106745467, source 5b4f3d145ac340833c7e2f3b3ca72d6d4a66b717. Use exact installed version and record screenshots, settings, logs and observations.
- [ ] Install/update using normal in-app flow; check installed ID; verify game path, palm override, PBR, saved settings, backups and application entry.
- [ ] Active terrain layers: export known original and current layer; import recognisable valid square PNG, verify real ground changes immediately and adjacent layers remain intact; reload after external edit, restart, restore original. Invalid size/non-PNG must fail without changing working array. Check no-island behavior. Do not confuse Raw/S_TileLandscape with active LND array. Verify water and small bump raw edits independently.
- [ ] Verify Gaussian-weighted shadow filtering at 512/1024/2048/4096, compare off/mask, check tree silhouettes, slopes and shoreline; terrain casts OFF remains default. Check DOF on/off, far-only focus, depth boundaries, sky, UI. Verify smoothed normals on adjacent land blocks; no geometry/collision changes.
- [ ] Compare Classic/Performance/High/Cinematic and save/load Custom including DOF; restart and update preserve state. Camera controls and preview do not interfere. Test restore geometry vs shared texture separately, update rollback with backups. Record FPS, frame times, resolution, hardware, settings, scene (owner's 500 FPS is not a controlled benchmark).
- [ ] Fix regressions with specific tests. Acceptance: owner confirms latest build behaves as intended or explicitly records deferred issues. Do not proceed until blocking problems resolved.

## R00-T1 — Terrain surface controls (In progress; owner-requested R00 refinement)
Owner confirms most layers imported, reports coarse 1024 texture tiling. Source implementation: global world-space repeat scale, bump/detail scales and strengths, repeat wrapping, array mipmaps/anisotropic fallback and improved PNG resampling; save Custom. CI and owner testing pending. Acceptance: compare 1x, 4x, 8x and fractional scale across block boundaries, correct material blends and footprints, inspect active array resolution, test far/near filtering, restart settings, memory and FPS. Per-layer scale addressed in R00-T2; geometric sculpting deferred. T1 run 49161674463 failed at incomplete interface in Gui.cpp, corrected in T2; retest pending. Do not mark R00 complete yet.

## R00-T2 — Independent material mapping (In progress)
Owner requests per-layer frequency and nonseamless image handling. Implement global inheritance, absolute repeat count, original block clamp and single image over island extent; atomic island-specific persistence, safe optional interface, T1 compile header fix. Acceptance: mixed scales on blended materials, unique image unaffected by global changes, correct whole-island orientation, save/restart and island separation, shader pipeline and regression tests. No physical terrain changes. CI/owner test pending.

## R00-C1 — Original/remastered comparison and public project overview (In progress)
Owner requests top-bar original toggle and full public project page. Website overview commit 94d2c83ee2ca0d85bed735148740c078be2c6c3f; six authentic screenshots and three sliders on public and private pages committed as 6da75b2c3131bfd1e190949de7fce14c8377e65e; deployment run 49175144847 in progress at inspection. Original mode uses retained original terrain, textures and geometry with PW enhancements off; session-only, no edits or preset changes. Matched sequential screenshots, not split-screen or original executable. Acceptance: switch repeatedly at same view, compare original/remastered screenshots, preserve settings/overrides, verify website public content and private login. T2 build 49165644169 passed; T1/T2 visual acceptance remains pending.

## R00-Q1 — Accidental Escape quit protection (Verified CI; owner pending)
Owner reports frequently pressing Esc accidentally; requested a quit confirmation. Escape (non-repeat) and menu Quit now use one native SDL confirmation dialog, Cancel is default for Enter/Escape, only explicit Quit permits exit; failure/dismissal cancels. Repeated Escape ignored; running flag cannot be re-enabled by later input in same event queue. OS close/system quit and updater restart semantics unchanged. Added standalone quit-policy regression to dedicated Linux CI. Test in preview: tap Esc, press Enter/Escape or Cancel, hold Esc, explicitly Quit, test menu Quit, then verify updater restart and no change to local overrides. Run 49169827281 passed standalone regression step, failed engine compile due to nested namespace shadowing. Corrected namespace to existing global pw; dedicated build/publish run 49170167781 passed (quit regression, CTest 9/9, manager 3 tests); preview pw-editor-preview-49170167781 verified. Owner runtime test pending.

## R00-Q2 — Startup regression (Blocking; source fix pending CI)
Owner confirmed startup failure in 49175221608 and successful CLI rollback to 49167830390. Q1 running latch had false initial state; explicitly initialise desktop run before first Update, preserve windowless tests and quit latch, regression coverage added. Acceptance: dedicated build/publish, owner desktop starts and renders, Esc Cancel continues, explicit Quit exits, updater/rollback preserve assets. Do not reinstall affected previews.

## R01 — Reliable artist asset pipeline (Planned)
Improve source/current model export clarity and actual active OBJ export, material bundle consistency, path selection and readable diagnostics, transactional texture/model changes, shared atlas warnings, batch workflow and undo/restore. Test TreePalm + buildings/rocks, changed topology and UV seams, MTL references, reload and restart. Document Blender axes, UVs, scale and material rules; include generated material export if useful. Investigate arbitrary material slots and local texture IDs, not silently remap ambiguous bindings. Acceptance: repeatable export/edit/import with unchanged originals and correct visuals. No rigging/collision claims.

## R02 — Shadow and shoreline reliability (Planned)
Reproduce coastal angular AO band with AO/shadow/water toggles; determine alpha/depth vs terrain boundary. Validate projection/reversed-Z math, sampling, texel bias and surface discontinuities; dedicated depth-only caster path with cutout alpha and correct terrain receiver. Repair terrain self-shadowing before enabling it; consider cascades and moving sun only after stability. Improve shadow smoothness without excess blur, acne or detached contacts. Acceptance: object shadows on sand/slopes, no visible repeating bands, no coastal halos, documented performance and fallback.

## R03 — Procedural grass (Planned; next major visual feature)
Deterministic terrain-aware scatter, grass-only material/slope/height filtering, exclude paths, buildings, water and steep cliffs; use low-poly instanced cards/tufts, distance/density budget, frustum culling, fade, optional animation and cheap lighting. No changes to original gameplay/collision. Controls Off/Low/High and density/range, saved in Custom. Acceptance: stable coverage, no obvious popping/overlap, grass off has no draw cost, measurable performance on lower-end configuration.

## R04 — Vegetation motion and lighting (Planned)
Wind with coherent gusts, separate trunk stability and leaf motion, optional foliage transmission, alpha-safe material and shadow matching, preserve remastered UVs and silhouettes. Keep deformation GPU-side and scalable. Acceptance: vegetation visibly alive, no swimming textures or mismatched shadow motion, disabled fallback.

## R05 — Water and shoreline (Planned)
Improve wave normals, Fresnel/reflection, shallow-water colour and smooth shoreline/foam; avoid costly mandatory refraction/reflection passes. Coordinate with R02. Acceptance: no hard coast seams, underwater/above-water transition, reflections stable, configurable cost.

## R06 — Terrain materials and detail (Planned)
Authored/generated terrain normal/roughness support, detail tiling and mip filtering with material blends, reduce stretched cliff textures via slope-aware/triplanar optional path, investigate render-only geometric smoothing/tessellation only after validating original collision/placement. Acceptance: smoother appearance without changing gameplay terrain heights or breaking LND import; configurable memory budget.

## R07 — Atmosphere and sky (Planned)
Sky/ambient environment lighting and colour continuity through time of day; optional height fog, sunlight shafts and low-resolution volumetric approximation with bounded samples. Evaluate true bloom/tonemapping and full linear-light path/IBL in staged work, not a rewrite. Acceptance: daylight/dusk/night consistency, no sky boundary halos, optional effects with cheap fallback.

## R08 — Advanced asset support (Planned)
Rig-aware import/export (evaluate glTF), embedded creature skin editing, animation/skeleton preservation, new material slots/IDs and optional collision/bounds regeneration with explicit gameplay validation. Upgrade LOD tiers or impostors only for measured need. Acceptance: original animations/collision unaffected by default and explicit reversible upgraded assets.

## R09 — Performance and distribution hardening (Planned, continuous budgets)
Repeatable benchmark matrix on owner GTX1660 and lower-end hardware or explicitly labelled proxy, CPU/GPU timing/memory and draw-call checks, settings persistence migration, independent release signing, installer/updater rollback, offline behavior, failure recovery, license attribution and cross-platform feasibility only if owner wants it. Preserve native Linux target. Audit CI and avoid redundant release work. Acceptance: reproducible data, fallback on unsupported features, no asset loss, all dedicated tests pass, owner acceptance before stable promotion. No fabricated target FPS.

## R10 — Creative remaster and gameplay validation (Planned; content may proceed independently)
Owner's art production: upgrade terrain/nature, then architecture, props, UI and creatures as desired. Track asset IDs and changes locally; never publish original assets in engine repo. Validate campaign/islands, interaction, quests, creatures, save/load and performance against legally obtained data. Establish distributable original-asset-free override pack only with rights confirmed. Acceptance: owner approves artistic direction and known gameplay scope; no claim of full parity without tests.

## Update after EVERY step
Update relevant checkboxes/status, dates, evidence and next dependency. Keep incomplete items unchecked. Any new task gets a stable ID, scope, acceptance criteria and status. Use AGENTS.md mandatory procedure; preserve HANDOFF historical entries. A docs-only commit does not establish new engine acceptance.
