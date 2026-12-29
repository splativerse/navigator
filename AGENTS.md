# Working on Navigator

Read [interaction design](line/navigation.md), [session commands](line/README.md)
and the [programming guide](https://github.com/splativerse/splativerse/blob/main/programs/README.md).

- Keep selection, current scope and Ray's observer distinct. System explains
  an object, Spatial shows relationships, Light edits spectral profiles.
  Preserve focus across views. Up opens the parent. Back restores history.
  Check the return trip, with Follow Ray off and on, after navigation changes.
- Run diagnostics through SessionTools and ProviderJob. The wind study
  starts at the live Ray pose. A site query uses the selected map point.
  Keep projected wetness separate from the provider's physical estimate. Test script ordering, cancellation, report
  links and missing providers. Keep physical calculations in providers.
- Terminal, Navigator and Ray's palette share commands. Automation owns
  ordering, waits and cleanup. SessionPrograms connects completions to it.
  Add commands through the dispatcher and update help, completion, tests
  and the programming guide together. Keep observation sockets read-only.
- Publish only completed search pages. Preserve both the provider values
  and the formatted table. Saved records must never supply commands or
  replace the live search cursor. Exercise saved_search and nearby_search
  in line/test.py with isolated settings.
- Keep startup.json separate from observer and passage files. Test both
  the pin command and Explore menu with a generated body. The launcher
  owns fallback and restore precedence. Avoid deriving keys from labels.
- Interactive clients can connect before any bodies arrive. Handle an
  empty snapshot and incremental updates. Keep provider work off the GUI
  thread and check `./splat journey startup --generation-delay 3` from
  the application checkout when changing session startup.
- Stage later provider requests in ProviderJob. Apply results on the session
  thread and preserve foreground ordering and cancellation. Check prompt
  focus with `./splat journey prompt`. Use `./splat journey recovery` to
  compare a rendered camera across processes. Keep observer checkpoints
  separate from selection and from the held route in Passage.
- Resolve point irradiance through the sampler capability. Keep site
  reports usable without renderer scenes. Check explicit zero, missing
  values, invalid units and a legacy sampler with the site test.
  For atmospheric readings keep `site BODY column` compatible with older
  providers. Compare origin and validity in the Session report with
  terminal details and run the application's `tests/ice_lift.py`.
  For shoreline evidence also run the application physical_contracts.py
  against the replacement sampler. Preserve the previous report on refusal.
  For suspended ice test both the inventory-only and adjusted levels formats.
  Keep supply and optical evidence optional for older providers. Verify
  zero depth, missing inputs and both methods with the site test and the
  application’s `./splat journey particles`.
  For `site BODY column zones`, run the `site` test and the application’s
  `tests/regional_ice.py` with the matching Bodies sampler. Preserve the
  selected site and the separate meanings of zero and missing supply.
  For wind evidence, check the directed column's refusal, rigid and
  torque-free limits, seasonal profile count and missing momentum fields.
  Run the application's `tests/ice_slip.py` with the matching sampler.
  For shared flow compare directed depths to the applied sphere in
  `./splat journey flow`. Keep haze independent of ice and check the
  explicit zero, missing inventory and omitted legacy field in `site`.
- Keep the session clock independent of Ray tracks and flight duration.
  Preserve explicit zero and authored lighting as distinct states. Run
  `ctest --test-dir build -R '^clock$'` with matching Bodies tools after
  changing epoch handling, scene preparation or recovery. Require a
  matching completed frame for a live preview tick. Keep the previous
  checkpoint until full scene and camera restoration succeed.
  For interpolated sphere updates, exercise interruption between endpoints.
  Transfer only a camera from the same interval, request and scene serial.
  For attachment changes run the focus-frame test and the application's
  `./splat journey frame-step`. Keep system origins in physical metres
  until subtraction and check both camera direction and position on return.
- Preview drafts in Light. Publish only saved, validated profiles to the
  viewer. Expose the difference between requested and rendered mappings.
- Build with cmake --build build --target ray_line after configuring as in
  README.md. Choose focused CTest names such as line, service, light,
  mapping, globe, orbits or scale. Use the sibling Bodies build for session
  checks. For a UI change inspect the actual interaction on a display.

Check crossing and survey changes in line/test.py, then use the application
journey exploration for a live restart. Allow browsing independently of
Follow Ray. Use canCross for availability and passage.host for the committed
route. Require a renderer-confirmed stop before saving. Keep measurement
in Ray and label graph facts separately in the survey. Check the nearest
placement and the camera region separately with the application's
`revisit --walk-regions` journey. Preserve incomplete results and support
older Ray versions without a neighbourhood search.
