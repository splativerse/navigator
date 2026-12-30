# Working on Navigator

Read [interaction design](line/navigation.md), [session commands](line/README.md)
and the [programming guide](https://github.com/splativerse/splativerse/blob/main/programs/README.md).

- Keep selection, current scope and Ray's observer distinct. System explains
  an object, Spatial shows relationships, Optics & Light edits the view.
  Preserve focus across views. Up opens the parent. Back restores history.
  Check the return trip, with Follow Ray off and on, after navigation changes.
- Run diagnostics through SessionTools and ProviderJob. Wind fetch and
  survey use Ray's live observer. A geographical `site` query samples
  explicit coordinates or the point chosen on the map. Test `tool site-report`
  after a column query, a refusal and a clock change. It should still
  export the last successful geographical site at its recorded time.
  Keep projected wetness separate from the provider's physical estimate.
  Test script ordering, cancellation, report links and missing providers.
  Keep physical calculations in providers.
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
  For envelope changes run the application's `tests/column_delivery.py`
  and `./splat journey envelope`. Run the `clock` test for both
  `scene-view` and separate camera restores. Compare the transition with
  the application's `tests/envelope_exposure.py` before relying on the
  settled clips. Keep the global bulk radius separate
  from the radius of a particular pressure level.
  For shoreline evidence also run the application physical_contracts.py
  against the replacement sampler. Preserve the previous report on refusal.
  For suspended ice test both the inventory-only and adjusted levels formats.
  Keep supply and optical evidence optional for older providers. Verify
  zero depth, missing inputs and both methods with the site test and the
  application’s `./splat journey particles`.
  For `site BODY column zones`, run the `site` test and the application’s
  `tests/regional_ice.py` with the matching Bodies sampler. Compare the
  [regional layer](line/README.md#inspect-regional-ice) with the ordinary
  column at 80° north and the equator. Check supported area, local supply
  status and reason, optional 16-bit precision, zero extinction and rewind.
  For a rendered comparison use the application’s `tests/region_flight.py`.
  For wind evidence, check the directed column's refusal, rigid and
  torque-free limits, seasonal profile count and missing momentum fields.
  Run the application's `tests/ice_slip.py` with the matching sampler.
  Use `tests/ascent_wind.py` there to replay estimated wind as stated
  speed. Display attribution only when the provider supplies it.
  For shared flow compare directed depths to the applied sphere in
  `./splat journey flow`. Keep haze independent of ice and check the
  explicit zero, missing inventory and omitted legacy field in `site`.
- Keep the session clock independent of Ray tracks and flight duration.
  Preserve explicit zero and authored lighting as distinct states. Run
  `ctest --test-dir build -R '^(clock|clock-playback)$'` with matching Bodies tools after
  changing epoch handling, scene preparation or recovery. Require a
  matching completed frame for a live preview tick. Keep the previous
  checkpoint until full scene and camera restoration succeed.
  For a focus with an optical sheet, run the application’s
  `tests/season_play.py` with matching Bodies and Ray. Check the
  submitted mask, drift, light and attached pose through both crossings
  and compare the rebuilt scene after `clock pause`. Keep missing inputs
  distinct from measured zero. Leave unscoped previews inexpensive.
  For interpolated sphere updates, exercise interruption between endpoints.
  Transfer only a camera from the same interval, request and scene serial.
  For attachment changes run the focus-frame test and the application's
  `./splat journey frame-step`. Keep system origins in physical metres
  until subtraction and check both camera direction and position on return.
- Preview spectral drafts in Optics & Light. Publish only saved, validated
  mappings to the viewer. Keep the saved pane identifier `Light`. Exercise
  `light` and `settings` for the shared controls, including a Ray that
  lacks optional commands. Keep visual effects separate from the spectrum.
- Build with `cmake --build build --target ray_line` after configuring as in
  [README.md](README.md#building-the-line-window-and-figures). Build the
  relevant C++ test targets too. Check `ctest --test-dir build -N` for
  `site` and `clock` after configuring with the sibling Bodies sampler.
  Keep the [CI Bodies revision](.github/workflows/tests.yml) compatible
  with the generator properties and sample fields used in those tests.
  For a UI change inspect the actual interaction on a display.

Check crossing and survey changes in line/test.py, then use the application
journey exploration for a live restart. Allow browsing independently of
Follow Ray. Use canCross for availability and passage.host for the committed
route. Require a renderer-confirmed stop before saving. Keep measurement
in Ray and label graph facts separately in the survey. Check the nearest
placement and the camera region separately with the application's
`revisit --walk-regions` journey. Preserve incomplete results and support
older Ray versions without a neighbourhood search.
