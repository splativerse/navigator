# A command line over a generated system

Start with [a session through the application launcher](../README.md#try-a-session)
or the [seven-step walkthrough](WALK.md). Jump to [commands](#words),
[observations](#choose-an-observation), [regional ice](#inspect-regional-ice),
[the clock](#inspect-a-physical-instant) or
[selection and shared shortcuts](navigation.md#inspect-a-surface-in-both-windows).

`ray_line` is the program. It holds a system that [`system`](https://github.com/splativerse/bodies/blob/main/system/README.md) has generated, and everybody talks to it in lines of text: somebody at a terminal, a script, the navigator's window, another program.

```sh
cmake -B build && cmake --build build
./build/bin/ray_line 190                                  # alone, in the terminal
./build/bin/ray_line 190 --navigator                      # with the window of the navigator
./build/bin/ray_line ../bodies/system/kept-190.jsonl --navigator --shown p12 # with Ray after go p12 coast
./build/bin/ray_line ../bodies/system/kept-190.jsonl --navigator --shown p12 --start-orbit
printf 'at p4\nup\nstate p4.mass 2 jupiter\n' | ./build/bin/ray_line 190 --json
ctest --test-dir build
```

It needs Qt 6 with Network and Widgets. The navigator also needs what [its figures](../figure/README.md) need. The [first page](../README.md#the-other-programs) says where it looks for the other programs, and which options name them.

Use `ray_line 406 --with companions` with a Bodies build advertising the
`companions` part. Repeat `--with PART` for additional generator parts.
The same selection applies to seed changes, searches and nearby systems.
The optional parts appear as `systemParts` in session snapshots and
checkpoints. They scope both observer and crossing recovery. Reordering
or repeating options leaves the save location unchanged. Graph queries
still use the independent `--profile` selection.

Try `at s1` and inspect the secondary in Light. Set `clock set 7500` and
use `site p1.m1 5 12` to compare the two sources at one location.
If the sampler advertises `bodies.sample.irradiance`, each point inspection
includes `details.site.sources` for the primary and any accepted companion.
The sampler supplies these even without Ray or preview scenes. Each flux
in W/m² assumes a surface facing that source before shading or absorption.
Footprint inspections omit these point values. Older samplers can still
resolve the stellar IDs of a multi-light preview when one is available.

In an interactive terminal or with `--navigator`, the command line opens while
the providers prepare the first system. Try `help` right away. Commands that
need a system wait in the foreground queue. You can browse the diagram as soon
as the bodies arrive, even while the first Ray scene is being prepared.
When Ray advertises `viewpoint launch`, the first named destination also
guides tile preparation before the first draw. The usual arrival check
still runs. Home returns to the scene's authored camera. Earlier renderers
receive the destination after launch.
For a saved observer, `camera launch-restore` lets Navigator pass the
exact camera to Ray before tile preparation. Navigator still waits for
the rendered restore receipt. Earlier versions take the same token
through stdin once their opening scene is ready.
Headless sessions and scripts piped in without Navigator still receive a
complete first system.

Later requests share one worker for system generation, scene preparation,
map queries, snapshots, exports and routes for `cross start` and `cross resume`. Commands
that depend on those results wait in order. While a provider is working,
try `help`, inspect the log or connect another client. Disconnecting the
requesting client leaves the session running. Press Esc in the terminal
to cancel a request, use `run stop` to stop a program or `quit yes` to
exit. Piped commands keep their order, including a final `quit`.

The worker writes `keep` and `snapshot > FILE` exports to a temporary
file in the destination directory. It publishes the finished file only
if the name is still available. Cancellation takes effect between blocks
and before publication. A blocked filesystem call must return first.
The session sends the result to clients. A program that opens a scene also
waits for Ray's acknowledgement before its next step.

Add `--start-orbit` to `--navigator --shown p12` to restore a compatible
observer or issue `go p12 orbit` once.
With just `--shown p12`, you choose when to open Ray. An explicit `--scene`,
`--resume` or `--run` supplies its own starting instructions and excludes
`--start-orbit`. A startup program runs after the system is ready.

### Return to the last view

An interactive session can save a rendered view when Ray closes normally
or on `quit yes`. Use `--restore` to read it in a terminal-only session.
Use `--fresh` to ignore a previous save and allow a replacement on exit,
or `--no-session` to leave the file alone. Startup programs and headless
queries skip this feature. Held crossings use their own `--resume` file.

A startup pin selects an unedited generated home. After `seed 17305 p2`,
use **Explore → Pin startup orbit around p2** or `pin orbit p2`. Use `pin`
to inspect it. The application validates `startup.json` against the
generator, profile, module set and planet or moon. An ordinary launch
resumes a compatible observer at that home before trying the orbit.
`pin clear` leaves saved observers intact. See the
[recorded procedure](https://github.com/splativerse/splativerse/blob/main/programs/README.md#discover-and-pin-a-generated-coast).

Each profile and home system has a private `sessions/<id>/session.json`
under the settings directory. The session regenerates the original body
view or resolves an installed scene, compares the scene revision and asks
Ray to restore the camera and scene clock. Watch `changed: checkpoint` for
`restoring`, `restored` and `saved`. Confirmation requires a completed GPU
frame. It cannot tell when the desktop displayed it. Selecting another
object has no effect on this camera. A failed load, unfinished flight or
incompatible file leaves the last good save in place. Unsaved system edits
and external scene paths cannot be reconstructed.

If an older save used the original sphere for a frozen sea, a newer
Ray can offer a different radius for the same terrain. Navigator retries
the original projection when the new terrain identifier adds a radius
to the saved address. The regenerated scene must still match the saved
revision, including any absolute include paths. Keep the same scene
directory when testing an upgrade.

After a successful restore the original frozen-sea projection stays
active for that system during this session, including return visits
and clock changes. Other systems use the full renderer capabilities.
Use `--no-session` to try a new projection without replacing the save.
Copy an address from the active scene before using `ray goto` or
`ray fly-to`. An address for another sphere cannot transfer a camera.

The terminal and Navigator share a command history and selection. Leave the terminal open to keep working after closing either window. In an interactive terminal the current context is cyan, pane names are yellow and errors are red. Set `NO_COLOR=1` for plain colours. Tab completes HUD modes after `ray hud `. Ordinary replies go to stdout and command refusals go to stderr. With `--json`, stdout carries structured events, including refusals. Add `--log FILE` to either mode to record those same events in a new, private JSON Lines file. Choose a fresh name for each run. The log can contain commands, paths, generated data and Ray output.

### Choose an observation

The terminal and Navigator's **Session** pane show the same results.
Try these in `./splat 190 --browse --no-session` from the application
checkout. The first four rows work before opening Ray.

| Command | What it uses |
| --- | --- |
| `why p12.water` | The rule and inputs behind a whole-body property. |
| [`site p12 31.5 N 14 W`](#inspect-a-selected-site) | A specific point in the browsed system. Add `within 100` to inspect a footprint. |
| [`site p12 column`](#inspect-an-atmospheric-column) | The atmospheric reference. Add coordinates to probe the optical depth or `zones` for the [regional table](#inspect-regional-ice). |
| `tool site-report` | The last successful geographical point or footprint at its recorded time, exported as HTML and JSON. |
| [`survey`](#survey-the-terrain) | Rendered ground below Ray's current camera. Try `go p12 coast` and wait for the view to load first. |
| [`tool wind-fetch 6 90 12`](#registered-diagnostics) | The current Ray pose at a shoreline, with the wind tool installed. |

Selecting another point moves the map crosshair. Choose **Inspect site**
to get a new observation. A column reading, a refused request or a
clock change leaves the last geographical observation available for
export. Repeat the site query at the new time to take a fresh reading.
With `--json`, look for `entry.details.site` or `entry.details.column`.
The [live survey](#survey-the-terrain) has its own `survey` event.

### Read a property

Choose **Inspect** and click a property to see its source. When the
provider supplies `envelope-*` fields, they appear with the other body
properties. Hover over a row to read the full value and provider notes.
The visible layer of a gas envelope is an estimate at the body's
reference radius. It supplies no local weather or surface pressure.

Try `values p3 gas-scatter` after `seed 16` to see all three optical
depths. Read a selected body's property with `cat $selection.gas-scatter`.
A complete query preserves every component of long vectors that are
shortened in tables. An explicit null reads as `unknown`. Zero and
false remain values.

### Inspect an atmospheric column

Use `site p3 column` to inspect the current atmospheric reference.
This works even without solid ground. To inspect optical depth along
a particular direction, try `site p3 column 12 N 52 E`. The direction
uses the rotating body's coordinates. In the structured response,
`direction` gives degrees and `metres` holds a unit vector from the
centre. The reference itself stays spherical. A missing pressure or radius
on a deep envelope leaves it unknown. The structured reply includes
`details.column.fields` with units, availability and provider evidence.
Inspecting the column preserves the last geographical site used by
analysis tools. See the [bounded scenario](https://github.com/splativerse/splativerse/blob/main/programs/README.md#inspect-a-gas-envelope).

**Global envelope** describes the visible layer at the bulk radius. To
compare its estimated jet spacing with the pressure reference, try

```text
seed 278
clock set 36000
site p7 column 0 0
site p2 column
state p7.envelope-wind 0 m/s
site p7 column
```

On p7 the provider draws an RMS eddy speed and estimates a spacing even
while pressure is unknown. The coordinates select the optical probe.
The eddy speed describes the whole envelope and gives no local wind
direction. On p2 the report explains why the spacing is unresolved.
The final reading keeps the stated zero speed and the provider's reason
for declining a spacing.

Read `details.column.envelope["bodies.envelope-wind"]` for the source,
origin, units and limits. The group also preserves the layer, bulk radius,
rotation, reference latitude, Coriolis gradient and jet spacing when
supplied. A stated pressure radius stays in `details.column.fields`.
If every envelope reading is inapplicable, the reasons remain in JSON
and the terminal skips the section. Older samplers can omit the group.

**Dry gas molar mass** gives the mass of one mole of the dry gas in g/mol.
**Dry gas exponent** describes how a rising dry parcel cools as pressure
falls. It is the ratio of the dry gas constant to its heat capacity at
constant pressure, a dimensionless number strictly between zero and one.

Compare three readings in the terminal or Navigator's Session pane.
Start with the initial mixture at the ground reference. Supply the same
molar mass, then try an explicit exponent at the same instant.

```text
seed 276
clock set 36000
site p1 column
state p1.level-molar-mass 28.0164 g/mol
site p1 column
state p1.level-dry-exponent 0.28
site p1 column
```

In the first reading Bodies derives both values from the validated
ground mixture. The exponent assumes fixed heat capacities near 250 K.
In the second reading the exponent becomes unknown. Even the same
stated mass could describe a different mixture. In the third reading
both values are stated. To repeat the first trial exactly, copy its
reported exponent in place of `0.28`. A separately supplied pressure
level also needs its own mass and exponent.

Read `bodies.column-molar-mass` and `bodies.column-dry-exponent` in
`details.column.fields`. Each available reading has an `origin`, shown
as **derived** for `follows` and **stated** for `stated`. The `validity`
text explains where each value applies.
For unavailable readings the report shows the status and the reason
from `none`. Older samplers can omit either field. Navigator leaves
omitted readings out of both the text and JSON.

**Haze optical depth** describes suspended particles independently of
ice. Try this in a fresh seed 276 session. The first observation
explains the missing input. The second shows zero aerosol depth.
The third shows a layer 5–12 km above the pressure reference.

```text
site p1 column 20 30
state p1.level-haze-fraction 0
site p1 column
state p1.level-haze-fraction 0.0001
state p1.level-haze-extinction 2 m2/kg
state p1.level-haze-base 5000 m
state p1.level-haze-top 12000 m
state p1.level-haze-red 0.5
state p1.level-haze-green 0.75
state p1.level-haze-blue 1
site p1 column
```

For a positive depth, read `bodies.column-haze` in `details.column.fields`.
The `haze` object gives the reference and body radii, base and top
heights in metres, suspended mass fraction, mass per area in kg/m²,
extinction in m²/kg and red, green and blue single-scattering albedos.
Zero haze depth leaves other sources of extinction intact.
An undirected column omits unavailable haze from its text. Add
latitude and longitude to see the reason. The structured response
retains unavailable readings. Older providers may omit the field.

When the provider tests a rising parcel, **Ice saturation on lift** gives
its assessment across nine pressure levels and the rise above the reference
at the lowest pressure. `dry` means the stated water supply is zero.
`below` means all sampled levels stay below saturation. `possible` means
an interval spans saturation. `above` means at least one sampled level
lies entirely above saturation. These estimates alone cannot establish
cloud or precipitation.

For the full profile, read `bodies.column-ice-lift` in `details.column.fields`.
Each entry in `levels` has a pressure in `pressurePa` and lower and upper
bounds in `riseM`, `temperatureK` and `iceRatio`.

**Suspended ice estimate** gives the predicted ice mass per square metre
from the reference up to half its pressure. Read `bodies.column-ice-stock`
for the two `cases` in order of increasing ice mass. Each case records
the initial temperature and water mole fraction, the temperature at the
top, and the split of total water between vapour and ice. Both trials
assume that all ice stays in the rising parcel. The range shows how
those two trials differ.

Revision 2 includes nine adjusted samples in each case's `levels`.
Check `pressurePa`, `riseM`, `temperatureK`, local `iceMassFraction` and
the contribution `iceKgM2` to the column. Navigator checks the order,
mass sum and final temperature before accepting the column. Revision 1
can still supply just the totals.

**Modelled ice supply** reports the ice mass per square metre before
particle loss. In `bodies.column-ice-supply`, `source` identifies the
lower of two trials (`bodies.column-ice-stock`), a selected seasonal
band (`bodies.column-band-ice`) or the regional field
(`bodies.column-regional-ice`). The first two include the reference radius
`referenceM` and the chosen `parcel` with its nine levels and ice
centroid height `centroidM`. For two trials, `otherIceKgM2` gives the
other estimate. For a seasonal source, `band` records the latitude,
step and mass even when the probe is elsewhere.

**Reference vertical optical depth** gives the mean visible optical depth
before the map redistributes ice. In `bodies.column-ice-optics`, the `optics`
object records `retainedKgM2`, `lostKgM2` and `extinctionM2Kg`. Its
`method` is `stated` for a supplied extinction coefficient or `spheres`
for a particle estimate with `radiusM` and `particlesPerM2`. Zero supply
or complete loss gives depth zero without an `optics` object. A stated
coefficient of zero keeps the evidence. An unknown depth has a null
value and a reason in `none`. Older samplers can omit either field.

Use `level-ice-extinction` alone to state the coefficient. For a particle
estimate, supply the fraction `level-ice-retained` and the count per
square metre after loss in `level-ice-particles`. The provider reports
which assumptions it used in `validity`.

**Ice sheet peak optical depth** gives the maximum across the provider's
coarse map. With a positive peak the probe reports the local vertical
depth, which can still be zero. It defaults to 0°N 0°E. Read
`bodies.column-ice-sheet` for the map size, RGBA digest, radius ratio,
angular drift, phase and probe. A 16-bit optical map includes
`"precision": 16`. Older records omit this field. An optional `thicknessRatio` is the
full radial width in body radii. When present, `probe.resolvedDepth`
includes the finer pattern identified by `detail`. The displayed contrast
also depends on illumination, viewing angle and filtering.

When the sheet includes a `profile`, its own `radiusRatio` and
`thicknessRatio` give the centre and full width of the sampled layer
in body radii. The four `fractions` divide the vertical optical depth
among equal radial intervals from bottom to top. They sum to one.
The sheet's top-level ratios describe the uniform fallback, which can
span a different range. A clear probe can still report a profile for
the layer elsewhere on the globe.

For a profile with fine detail and a single wind, set
`level-ice-taper` between zero and 0.75. The column reports the
maximum fractional reduction in thickness as `taper` and the local
reduction as `probe.insetFraction`. Read `probe.baseRadiusRatio` and
`probe.topRadiusRatio` for the two resulting radii at the selected
coordinates. Each bin keeps its share of the local optical depth.
An explicit zero retains both original faces. Without this setting
the sampler omits the three local measurements.

For an ice source with positive optical depth, try
`state p5.level-wind-source ascent` in place of a stated
`level-east-wind`. Use `site p5 column 0 0` to inspect the result.
The column labels the estimated wind from ascent and gives its
westward speed and profile count. With a separate upper wind the
estimate applies to the lower half. A directed query also shows
why the provider could not supply a layer.

In the sheet's optional `ascentWind` record, `method` is `ascent`.
Read `spinRadPerSec`, `referenceRadiusM`, `centroidRadiusM` and
`profiles` for the rotation, ascent radii and number of contributing
profiles. East is positive, so a westward `speedMps` is negative.
The angular drift is `speedMps` divided by `speedRadiusM`, which can
differ from the centroid radius. Older sheets and stated winds omit
the record.

By default all four intervals move together. If you also state
`level-upper-east-wind` in m/s, the column shows the drift and phase of
each half. In the sheet record, `driftRadPerSec` and `phaseRad` apply to
the bottom two intervals and `upperDriftRadPerSec` and `upperPhaseRad`
to the top two. A zero upper wind holds the top half still in the body
frame. The probe combines both halves at their respective phases, so
the coarse map peak is an upper bound on the combined coarse depth.
When present, `probe.lowerOpticalDepth` and `probe.upperOpticalDepth`
give the two map readings before weighting by the profile fractions.
`lowerResolvedDepth` and `upperResolvedDepth` include local detail.

To move the two layers inside one outline, set `level-ice-deformation`
after specifying both winds. Zero keeps a rigid outline and one gives
the full latitude-dependent bend. A directed query labels the shared
outline. The two coarse depths agree while local detail can differ.
Omitting the setting retains the two translated copies.

To model the upper wind from the lower wind and the rise of the ice,
set `level-ice-slip` instead of `level-upper-east-wind`. Zero keeps both
halves moving together. One represents a torque-free ascent. Values in
between interpolate the two rates. The column labels a modelled upper
wind and shows the slip fraction. The sheet's `momentum` record includes
`slip`, the body's `spinRadPerSec`, the two representative radii
(`lowerRadiusM`, `upperRadiusM`) and the number of contributing
`profiles`. Seasonal bands use annual mean radii so the phase stays
continuous across model steps.
If you set both wind options, `site BODY column LAT LON` shows the
provider's reason for rejecting the combination.

With a seasonal sheet, **source band** shows the latitude, current step
and retained ice supplying the whole layer. **Probe** measures the depth
at your selected point. For instance, on seed 704 set
`state p2.level-ice-latitude 80 degree`, `state p2.level-east-wind 25 m/s`
and `state p2.level-ice-extinction 2 m2/kg`. At clock zero, compare
`site p2 column 80 0` with `site p2 column 0 0`. The source stays at
80° north and the equatorial probe is clear. The JSON field
`bodies.column-band-ice` retains the complete source observation,
including the reason when the selected source is unavailable.

Try `seed 704` and `site p2 column 80 0` for the **Seasonal ice trial**.
The provider tests 24 hypothetical sea-level land parcels at the nearest
10° latitude, rounding ties away from the equator. The line gives the
accepted count and peak equilibrium ice in kg/m². A supported dry parcel
can return zero. Compare `site p2 column 0 0` for an unsupported latitude.
Read `details.column.fields["bodies.column-seasonal-ice"]` for the climate
pressure and each trial's starting conditions and water and ice masses,
or its rejection reason. The climate pressure is independent of the
column reference. The trial order has no mapping to the session clock.

When available, **Epoch ice** shows the model step selected for the
session clock at that latitude, the estimated ice mass in kg/m² and
solar declination. The provider uses a hypothetical parcel and the
planet's orbit around its primary. These estimates cannot establish
local weather. An unsupported step keeps its reason even when other
steps in the seasonal trial support ice.

On seed 704, compare `site p2 column 80 0` after `clock set 0` and
again after `clock set 12957624`, half a model year later. The step
changes from 10 to 22 and the estimated ice falls from about 0.331 to
0.078 kg/m². The seasonal peak stays the same.

Read `details.column.fields["bodies.column-epoch-ice"]` for the model
year length in `yearSeconds`, the elapsed fraction `yearFraction` and
the zero-based `step`. The display counts from 1 to 24. The same record
includes the starting temperature, water supply and climate pressure.

### Inspect regional ice

Use **Regional ice** to compare the same model step across a planet.
Start `./splat 704 --terminal --no-session` from the application checkout
or use `seed 704` in a paused session without a viewer.

```text
clock set 36000
site p2 column zones
site p2 column 80 0
```

The regional report runs from 90° south to 90° north in 10° steps.
Here 12 of 19 zones have estimates. The 80° north row and **Epoch ice**
in the directed reading both give 0.330596 kg/m². From 30° south to
30° north the water vapour fraction exceeds the dry lift model's limit.
Each available row shows ice and total water in kg/m² and the starting
temperature in kelvin. The count includes supported zero estimates.
Unknown, unsupported and inapplicable rows give their reasons. If the
whole estimate is unavailable, its reason applies to the request.
Neither an absent estimate nor a zero count establishes a clear sky.

Read `details.column.fields["bodies.column-regional-ice"]` for the
available count in `value`, all 19 `zones`, the clock mapping, climate
pressure, resolution and model limits. Only `column zones` requests
`--with=regional-ice` from the sampler. It uses the body centre and
leaves the last geographical site and Ray observer unchanged. With an
older sampler, use `site p2 column` or a directed reading.

To use these estimates for a drifting layer, continue in the same
session. The regional source takes a single east wind and a stated
extinction coefficient. Use a separate trial for a fixed source
latitude, a supplied parcel, a particle model or an upper wind.

```text
state p2.level-ice-source regional
state p2.level-east-wind 25 m/s
state p2.level-ice-extinction 0.25 m2/kg
site p2 column 80 0
site p2 column
site p2 column zones
```

**Modelled ice supply** now shows an area-weighted mean in kg/m² over
the supported part of the surface. At 36,000 s the 12 supported zones
span about 42.64% of this planet and average 3.713 kg/m². The percentage
measures where the model can estimate supply. Actual cloud cover remains
unknown. The reference depth uses that same area. The `regional` object
records the zero-based `step`, the count of zones in `available`,
their fraction of the whole surface in
`areaFraction` and the ice centroid height in `centroidM` above
`referenceM`. A regional mean has no single source parcel or band.

Compare the 80° north probe with the default probe at 0°N 0°E.
A positive sheet repeats the `regional` summary and uses one drift rate
across its 1024 × 512 map. At the equator in this example the provider
cannot estimate the supply. Read `probe.supplyStatus` and `probe.none`
for the refusal. The map renders zero depth there. A supported probe
can also have zero depth and reports `available`.

To see the layer in Ray, enter `go p2 globe`. Compare `site p2 column 80 0`
after `clock set 12957624` and again after `clock set 36000`. Wait for
each scene change if Ray is open. To clear the whole layer while keeping
the supply, set `state p2.level-ice-extinction 0 m2/kg`. See the
[application example and recorded comparison](https://github.com/splativerse/splativerse/blob/main/programs/README.md#render-regional-ice)
and [how Bodies accounts for the supported area](https://github.com/splativerse/bodies/blob/main/sample/README.md#regional-ice-layer).

An unavailable observation explains why in `none`. When pressure itself
is unavailable, the line shows that shared reason once. A directed
seasonal query can still report its own result or reason. Older providers
can omit these observations.

### Inspect a physical instant

`clock` reports the session time. Start `./splat 190 --terminal --no-session`
from the application checkout to compare two times at the same place
without opening Ray.

```text
clock set 0
site p12 27.6936909 -86.8752053
clock set 21600
site p12 27.6936909 -86.8752053
clock reset
```

Seconds count from the generated reality's epoch. Negative and fractional
values work from −10¹² through 10¹². At explicit zero the provider uses
its reference meridian. Reset restores the authored lighting chosen for
each view. The clock stays paused as you fly. Ray animation tracks and
recording time advance separately.

To move relative to a paused instant, try `clock step +10m` and
`clock step -10m`. Use seconds by default, or append `s`, `m`, `h` or
`d` for seconds, minutes, hours or 24-hour days. Fractional values work.
From authored lighting, the first step counts from physical zero.
Returning to zero preserves physical lighting. Use `clock reset` to
restore the authored view. Wait for a scene change to finish between steps.

| Task | Clock controls |
| --- | --- |
| Compare exact instants | Use `clock set SECONDS` or `clock step DELTA` while paused. With a generated view open, wait for [the full scene](#change-the-physical-time-in-ray) before measuring it. |
| [Watch orbits in Spatial](#play-time-while-browsing) | With Ray closed, try `clock speed 600`, then `clock play`. Use `clock speed -600` to reverse. |
| [Preview a moving sun](#preview-surface-illumination-in-ray) | Set an explicit epoch and open a supported ground scene. Use `clock play` after Ray has loaded it. |
| [Follow a rotating globe](#preview-rotation-while-following-the-focus) | At an explicit epoch attach with `clock frame focus`. Wait for confirmation before playing. Translating and inertial modes support paused steps. |
| Return to a full scene | Run `clock pause` and wait for the camera to be restored before a survey, edit or trip. Return to `clock frame world` before `clock reset`. |

Reversing the clock samples earlier physical times. It leaves camera
movements, graph edits and Ray's local simulation intact.
See [step through a sunset or reverse time](https://github.com/splativerse/splativerse/blob/main/programs/README.md#step-through-a-sunset-or-reverse-time).

For a groundless Cartesian view such as a debris belt, the session's
`body` identifies the navigation anchor. Inside `pose`, `body` identifies
the focused member. Its `bodyCenter`, `bodyRadius` and camera `position`
share scene units. Multiply distances by `metresPerUnit` for metres.
The observer can restore this pose across epochs without a surface address.

### Follow a rotating body across time steps

In a generated system such as 334, open a distant body with a resolved
rotation. Wait for Ray's first camera report after opening the orbit.

```text
clock set 0
go p3 orbit
clock frame focus
clock set 2400
clock set 0
clock frame world
```

The default world frame keeps the camera at its existing scene coordinates
when the scene supports a camera transfer. Focus keeps your offset and
orientation relative to the rotating body, including camera roll. Each
step preserves the lens. The transferred pose uses Cartesian coordinates.
Opening another body detaches the camera. Browsing in Navigator alone
does not move it. Return to the world frame before resetting the clock.

Two additional camera modes use paused steps. `clock frame translating`
follows the centre while keeping the camera offset and orientation in
the provider's system axes. `clock frame inertial` fixes the position
and orientation in that system as the centre moves. Both require
`focusFrame.reference`. Its `originM` locates the centre in physical
metres and the three columns of `axes` project system directions into
Ray. A moving primary in a binary can supply translation. Inertial
hold needs a fixed system origin. Switch to `focus` for live rotation.

Attach at a paused, explicit epoch. The scene provider must supply
`render[body].focusFrame` in the same units as Ray's distant sphere.
Navigator checks the focus, scale, geometry, epoch and scene serial on a
completed frame. It rejects a missing frame or a change in scale and
publishes the new clock only when Ray confirms the replacement. Wait for
the loading result after attaching or stepping. A failed replacement
keeps the previous checkpoint. Reopen the body if Ray reports a restore
failure. Attached sessions carry the chosen mode in `clock.frame` and
`clock.focusId`. Restart checks the saved frame against both the regenerated
scene and the newly rendered sphere. Older saves use the world frame.

### Preview rotation while following the focus

After `clock frame focus` succeeds on 334 p3 in orbit, try these commands.

```text
clock speed 2400
clock play
clock pause
```

Let the body rotate for a few seconds before pausing. Ray follows the
rotating surface with the camera. The focus sphere's own direct light
follows the same coordinate frame as its pole and meridian. The centre,
scale, other geometry and other light sources in Ray stay at their loaded
values. Navigator samples the moving system at each confirmed instant.
A motion event pairs the provider's `focusFrame` with Ray's `applied`
frame and reports
`clock.scope` as `focus-rotation-preview`.

**Seasonal ice during playback.** When the mapped focus has an optical
sheet contract, Navigator requests `--preview-sheet` for just that body
and instant. With Ray's `epoch-sheet` capability the same `epoch-focus`
request carries the new layer, light and rotation. The motion event
includes the provider's `sheet` and Ray's completed `applied` view.
When a profile uses taper, both records must agree on the amount,
including zero. A renderer without `sheet-taper` can use the original
profile. In that case Looks supplies `taperReason` on the sheet record.
Compare the two at a [seasonal step](#inspect-regional-ice). A clear
observation removes the layer. Missing supply, changed veil support
or an unmatched receipt stops playback at the last confirmed sample.
Use `clock pause` to resolve it before travelling. Use paused `clock set`
steps with older renderers. The base picture and neighbours stay fixed
during a preview.

The provider's quick `previewFocus` must initially match the loaded
`focusFrame`. Ray must advertise `epoch-focus` as a command and a
`distant` capability. Navigator checks the camera before playback and
requires each receipt to match the ticket, scene, original and requested
epochs, and focused sphere. Both the starting view and each preview must
confirm the sphere's `lightTowardWorld` and `lightStrength`. Older saved
attachments without these fields can still resume and step while paused.
A stale ticket is ignored. A timeout or
mismatch stops the clock at the last confirmed sample.

Run `clock pause` to rebuild the full scene there, including after
an interruption. This transfers the last confirmed camera, or the
starting camera if no tick completed. Wait for Ray to confirm the
replacement before switching frames, surveying or travelling. Quitting
during a preview leaves the previous checkpoint intact. If a renderer
or scene cannot preview rotation, step with `clock set SECONDS`.

### Play time while browsing

Start `./splat 3 --browse` in the application checkout. Open Spatial
and try these commands to watch the second debris belt with Ray closed.

```text
at b2
clock speed 100000
clock play
```

The bottom status line shows the latest sampled seconds and speed. The
rate counts simulation seconds per elapsed second. Choose a nonzero
rate with magnitude up to 1,000,000. Use `clock speed -600` to run
backwards by ten simulated minutes per second. Changing the speed keeps the requested time continuous.
Playback starts at the current explicit instant or selects physical zero
when leaving authored lighting. It samples at most four times per second,
so high rates can skip entire orbits. The provider skips missed updates
while a command is using the worker. A failed sample pauses at the last
confirmed time.

Run `clock pause` to resolve one final instant. You can now open Ray or
change the system. Pause first before editing, resetting or setting time.
Speed and running state last only for this session. Browsing alone never
overwrites a rendered checkpoint. Unsupported views and crossings retain
the existing paused clock.

### Preview surface illumination in Ray

At a paused physical instant with a supported surface scene open, try
`clock speed 3600` followed by `clock play`. A motion event carries the
graph sample and the matching completed frame in `applied`. Read
`clock.scope` to see which parts of the scene update.

| Scope | Changes during playback |
| --- | --- |
| `primary-light-preview` | The primary light and anchored sea phases |
| `directional-light-preview` | Both direct lights on dry, airless terrain, including the second light’s local hard shadows |

For a two-light example, start system 406 with `--with companions`, run
`clock set 0`, then `go p1.m1 orbit`. Wait for Ray to display the moon
before starting playback. The scene adapter supplies the source identities
and the numeric settings for both lights. Ray must advertise `epoch-lights`
in its commands and its directional capabilities. Navigator checks both
slots in `applied.terrain.directionalLights` against the requested frame.
A missing source or a changed shadow policy stops playback at the last
confirmed instant.

When Ray advertises `far-lights epoch-axes` and the provider gives a
`previewSky`, both light previews also turn the angular star field.
Navigator composes the inverse current frame with the loaded frame. It
accepts a tick only when `applied.farLights` confirms both epochs, the
nine coefficients of `loadedFromWorld` and submission to the renderer.
If Ray also advertises `distant epoch-spheres` and the provider supplies
`previewSky.spheres`, the same tick includes the positions, spin,
lighting and orbit guides of the loaded spheres. Navigator checks the
complete `applied.distant.spheres` receipt against that sample, including
bodies outside the view. A changed roster, radius or missing field stops
the preview. The transport accepts up to 128 spheres and 128 KiB per
encoded update.

By default Ray gets up to 148 ms to move from a submitted sky to the
next bounded sphere snapshot. Change **Clock blend** under
[Optics & Light](#optics-and-motion) or use `set clock-blend 0` to
disable it. The allowed range is 0–200 ms. Older renderers
can ignore the request. Check `applied.epochSegment.intermediateFrames`
for what the renderer actually submitted. Time spent resolving the
next sample can still produce a visible pause.

The session commits only the exact endpoint. If a display change
interrupts the segment, use `clock pause`. Navigator may recover the
camera from a matching in-flight interval on the same scene and request.
The new scene takes its physical time from the last confirmed endpoint.

Each playback tick keeps the physical light samples, positions and
debris for the full system. Renderer bindings in `motion.illumination`
belong only to the body Ray is displaying. Browser-only ticks carry no
renderer bindings. When the provider advertises `--preview-only`,
Navigator requests just that viewpoint or `-` while browsing. For older
providers Navigator filters the extra bindings before publishing.
Discovery and paused snapshots keep their ordinary quick queries.

Earlier providers and renderers retain the preview features they
support. Without sphere updates, distant positions remain fixed until
pause. Loaded textures, ring descriptors and thermal inputs always
require a fresh scene. You can inspect graph sites while playing. Live
surveys and movement between systems require a full scene.

Use `clock pause` to load that scene at the last confirmed observation.
Wait for the viewer to restore the camera before surveying. After a failed
update the same command resolves the last confirmed time. Quitting in
preview leaves the previous checkpoint intact.

### Change the physical time in Ray

A change asks the provider for updated positions and light directions.
Spatial uses the sampled positions. With a generated body open in Ray,
the session also prepares a new scene. On unchanged ground, the camera
keeps its position, orientation, lens, exposure and walk or flight mode.
Wait for Ray to confirm the view and for a matching live camera before running a
diagnostic. Changes while browsing away from Ray's system require
returning to that system first. Finish a crossing and open a body before
changing the clock again.

The clock can drive site queries without opening Ray. An older provider
that cannot resolve the requested instant rejects the change. Viewing
an explicit instant in Ray also requires its `epoch` scene form.

A confirmed body checkpoint stores the physical clock separately from
the local track clock. Restore reconstructs the scene at that epoch
before checking its revision. Older checkpoints restore their track
time under authored lighting. Held crossings preserve their own paused
epoch through `cross resume`.

## Session programs

`run list` lists the installed command files. `run NAME` shares the same
dispatcher as interactive input. Use `run status` or `run stop`. A
program declares `mode async` for concurrent interaction or uses the
default foreground mode. The application supplies the directory with
`--programs` and can launch with `--run NAME --exit-after`. See the
[program syntax and example](https://github.com/splativerse/splativerse/blob/main/programs/README.md).

Automation handles ordering, waits and deferred commands. SessionPrograms
adapts the input queue and completion notifications from graph queries,
frame requests and Ray. A viewer command acknowledgement means earlier
commands returned. A busy response causes `wait idle` to wait for a
flight. The session host knows nothing about the movie format.

### Terrain storage

When the launcher supplies the Planet cache diagnostic, use
`cache status`, `cache verify` and `cache prune` in a prompt or script.
Use `cache config` to see current limits and their sources.
`cache set limit 16GiB reserve 24GiB target 75` saves a policy shared
by sessions using this terrain cache. Any single pair works too.
`cache reset target` clears one key and `cache reset` clears all three.
Environment overrides remain in effect. Run `cache prune` to apply a
lower budget immediately when the producer is idle.
The worker handles the request outside the UI thread. The online
observer records a terrain reference after a successful checkpoint.
A later destination request cannot change which terrain gets saved.

### Registered diagnostics

Run `tool` to list available diagnostics. Use Tab after `tool ` or
`help tool ` to complete a name. For example, a launcher with the
shoreline tool installed can compare two wind speeds at Ray's current
shoreline position. Wait for the live camera after travel or a clock change.

```text
help tool wind-fetch
tool wind-fetch 6 90 12
```

The terminal prints the paths of generated reports, including when a
program exits automatically. Use `show NUMBER` to revisit the result.
The command entry carries a short `summary` and structured `details`.
For a report, `details.reports` lists the HTML paths and `details.data`
names the data file. The listing supplies `details.tools` with the
name, usage and summary of each registered diagnostic.

A command file can use the same `tool` command. Even in `mode async`,
the next step waits for the result. Ray can attach a live camera sample
to its command acknowledgement, so a tool after `go` can use the new
position. Use `wait idle` for a flight that must reach its destination.
With older viewers a current pose may be unavailable.

The application supplies `--tools FILE` at startup. This must be an
absolute path to a trusted Python runner. Navigator reads its registry
once with `python3 -I FILE --list`. Only registered names can invoke
`python3 -I FILE --run`. The runner receives a JSON object on standard
input containing `name`, an array of string `args` and the current
`session` snapshot. No executable path comes from a command file. The
runner is trusted code with the user's filesystem access. It must
validate its arguments and confine report writes.

Discovery has a 3 second limit. A run has a 60 second limit and accepts
up to 32 arguments totaling 4,096 UTF-8 bytes. Requests include the last site and can use
up to 128 KiB. Replies can use up to 64 KiB. Use Esc to interrupt a command or `run stop` to stop
a program. On Unix, cancellation also ends samplers that share the
runner's process group. Keep secrets out of command arguments because
the history and event log record commands.

## System and Spatial

**System** summarises the current focus. Use `at p12` for a globe and surface map or `at star` for the system diagram. A named system keeps its title. Numeric launch shortcuts select the generation input and the heading defaults to System.

**Spatial** uses the same selection and positions in a rotatable 3D view. Choose **true scale** and roll the wheel outward to leave the orbits. **Ctrl+wheel** changes the width by a factor of ten per notch. The **even scale** layout spaces the orbits for comparison and ends at the system boundary.

**From** marks the last system you browsed. Click its label to select that system or double-click to restore its last view. The marker stays visible beyond the star sample's radius when a position is available. Ray stays in place while you browse.

**Select** a body with one click. The card identifies the selection while the breadcrumb keeps showing the enclosing frame. **Open** or a double-click enters that body. Choose the preceding breadcrumb to open the parent. Choose **Inspect** and click a property to see how it was computed. The CLI provides the same calculation through `why p12.water`. **Back** and **Forward** retrace the frames you actually visited, including their selections and Spatial cameras. [Navigation design and examples](navigation.md) explain these distinctions.

The shared strip above System and Spatial combines scope names with powers of ten. Click either an available object name or its exponent to open it. Hover a tick for the width it represents. Returning to a parent keeps its visited child on the strip. **Nearby stars** puts the current system at the centre. System projects the neighbourhood onto the X–Z plane. Spatial uses all three coordinates. Bodies supplies the stellar positions in parsecs. Navigator keeps the nearest 256 neighbours and up to 1,792 bright stars, then adds the nearest remaining stars up to 4,096 total. Spatial’s **Radius** menu filters this sample by 3D distance from the view centre. Auto uses half the view width. A fixed radius in parsecs stays constant as you zoom. Changing the radius does not generate planetary systems. The catalogue count covers the full generator result. The display sample favours nearby and bright stars and cannot estimate population density.

Galaxy through Reality are reference scales. System shows reference distances while zooming through unpopulated scales. Spatial draws the galaxy centre when available and leaves missing structures empty. Selecting a reference scale leaves graph relationships and travel targets unchanged. Use **Return to** in a distant view to return to the local focus. Browsing leaves Ray alone. Choose a destination on a body card or enter `go p12 coast` to explore in Ray. The saved pane ID remains `Orbits`.

### Explore different planets

To [search around the current star](neighborhood-search.md), try `find near 5 16 kind=planet pressure>1`. This checks up to 16 hosts within 5 parsecs. Choose a row to inspect the matching system or use `find near more` to continue. The search uses the catalog independently of the dots in Spatial.

**Explore → Find worlds in 300 systems** opens a table of generated kinds. Choose a kind and open a result to inspect its diagram. The terminal offers the same search as `find 300 kinds` and accepts custom conditions such as `find 300 sea>.9 water=liquid`. [Follow an example from discovery to flight](navigation.md#find-another-world-like-this-one).

Use `find save NAME` to keep the last completed search page in
`searches/NAME.json` under the private settings directory. Choose a new
name of up to 64 letters, digits, hyphens or underscores, starting with
a letter or digit. `find read NAME` opens a read-only table in any later
session. It leaves the current selection, observer and live search cursor
alone. A changed or missing generator raises a warning. Reopen the record
as data only, even when it matches the current generator.

Choose **Explore → Planet types** to load the Bodies demonstration system, or start it directly with `./splat kinds`. This replaces the current local system. The CLI also supports `load kinds` and `undo`. Select a thumbnail to inspect the data, then click a value such as water to see its derivation. Double-click the body to open its diagram. The thumbnail is an estimate. Ray support varies by body and the mapped coastlines can differ.

### Browse a graph frame

Launch `./splat 190 --profile atlas` from the application workspace. Choose **Explore → Example atlas**. This sends `graph near any 0 0 0` to find the closest placed frame at the example origin. Use `graph near galaxy 0 0 0` to restrict the query by kind. The origin is independent of Ray's camera. A failed lookup leaves the current diagram intact.

Try `graph browse spiral`. System shows morphology, age, components and a route to the parent group. Spatial uses the same graph snapshot for the grid and parent inset. Marker centres follow module offsets, while small markers remain visible at a minimum size. Entries with missing positions stay in the list. The atlas example uses invented positions and viewing widths. A viewing width can encompass children and differs from a physical diameter.

Try `graph browse binary` and choose Spatial. **Zero at centre** identifies
the common orbital centre supplied by the atlas. The grid, height stops
and marker use positions relative to that node. The parent inset keeps
the system's position in the enclosing frame. Without a common reference,
the focus frame supplies zero. If its width is missing, Spatial fits the
measured children when their bounds give a positive diameter.

![The binary diagram with grid zero at the barycentre and a separate parent inset](figures/binary-spatial.png)

Click an item to highlight it in both views. Double-click or press Enter to enter it. Right-click for navigation options. In Spatial, drag to rotate and roll the wheel to zoom around the current focus. Open a child explicitly to change focus. The strip shows your branch at measured widths and dims unavailable choices. Click a name or wheel on the strip to retrace the path. Backspace opens the parent. Esc clears the selection. **Explore → Return to local system** returns to the generated system. A separate inspection query cannot replace a pinned browse path.

### Inspect a graph path

Start with `./splat 190 --profile atlas` in the application workspace and enter `graph path studio`. A second row above the diagram and Spatial shows the profile and each node returned by the graph. Click **satellite** to inspect the moon and its orbit reference. Click **studio → Resolve scene** to retrieve its asset, then click **studio** to read it. Click the profile label to hide the row. The example atlas and generated system are separate datasets. Inspecting the atlas preserves the generated selection and the Ray camera.

## Powers of ten

The strip stays in place from the millimetre to Reality, including when viewing the star and individual bodies. Wheel over the strip to move between available frames. Body labels use the nearest power of ten to their diameter. Scope labels are approximate. The tick spacing leaves room for names.

At **Reality**, System pairs a two-direction torus with a cube whose opposite faces meet in all three directions. Drag to choose a path. The demonstration snaps to whole wraps in X and Y with one wrap in Z so the path closes. The trace fades automatically. In Spatial, drag to turn the torus or hold Shift and drag to trace. The universe seed preview controls only the illustrative dots inside the torus. The system seed displayed alongside it remains unchanged.

## Words

For a short route, paste `at p3; go p3 -1.7747275 -169.9358368;` at the session
prompt and press Enter. Each command works like a separate line. The final
semicolon is optional. Empty segments are ignored. Quotes and backslashes
can protect a semicolon and stay in the text. Tab completes the last command.
For a pause between views, use a command file with explicit waits and one
command per line.

| Word | What it does |
| --- | --- |
| `at BODY`, `up` | Focus Navigator on a body. Use `up` to return to its parent. |
| `clock`, `clock set SECONDS`, `clock reset` | Read the clock, evaluate a physical instant or restore authored lighting. |
| `clock step DELTA` | Move a paused clock by a signed duration, for example `-30m`. |
| `clock speed RATE`, `clock play`, `clock pause` | Preview time in either direction. Pause to resolve the full scene before travel. |
| `clock frame MODE` | Choose [focus, translating, inertial or world](#follow-a-rotating-body-across-time-steps) while paused. |
| `site BODY LAT LON` | [Inspect a point](#inspect-a-selected-site). Add `within METRES`, optionally followed by `filter METRES` and `landscape`. |
| `site BODY column` | [Read the atmospheric reference](#inspect-an-atmospheric-column). Append `LAT LON` for a probe or `zones` for all latitudes. |
| `survey` | [Measure terrain below the live camera](#survey-the-terrain). |
| `tool`, `tool NAME [ARGS]` | List or run [registered diagnostics](#registered-diagnostics). |
| `state BODY.PROPERTY VALUE` | Set a property and recalculate values that depend on it. |
| `why BODY.PROPERTY` | Explain how a property was calculated. Use `why star.map`, `why p4.map` or `why p12.map` to inspect the Standpoint profile, layers and model limits. |
| `snapshot [BODY] [> FILE]` | Add the current diagram to the history. Use `> FILE` to save a PNG. |
| `picture [BODY]` | Generate a portrait and add it to history when ready. The launcher selects the portrait program with `--plate`. |
| `seed NUMBER`, `load FILE`, `keep FILE` | Generate a system, load a file or save the current system. Try `load 1797`, `load 190`, `load kinds` or `load sun`. |
| `sort well`, `sort orbit` | Sort the table by gravity well or orbital distance. |
| `filter [CONDITION ...]` | Dim bodies that fail any condition. Use `filter` alone to clear the filter. |
| `pan COLUMNS` | Scroll a wide diagram horizontally. |
| `undo` | Undo the last change. |
| `show [NUMBER]` | Show the full reply for a numbered entry. Omit NUMBER for the latest reply with details. |
| `list [WHAT]` | List objects orbiting the current or named body. Other options include `places`, `systems`, `settings`, `mappings`, `changes`, `scenes`, `history` and `commands`. |
| `tree [-a] [BODY]` | Show nested orbits. Use `-a` to include small moons and faint rings individually. |
| `grep TEXT` | Search the current system by name, type or feature. |
| `go BODY PLACE [fly]` | Jump to a named place or coordinates. Try `go p12 coast`, then `go p12 31.5 N 14 W fly`. Add `orbit` before `fly` for a high view. Press Esc in Ray or use `ray stop-flight` to stop here. |
| `set [NAME VALUE]` | View or change saved preferences for Navigator and Ray. |
| `mapping NAME CHANGE` | change which light becomes which color, or `copy`, `save`, `rename` and `remove` one |
| `navigator` | Open another Navigator window for this session. |
| `ray COMMAND` | Send a command to Ray. |
| `where` | Show the path to the current body, such as `/p4/m1`. |
| `values [BODY [PROPERTY]]` | Show properties and their sources, or read one complete value. |
| `frame` | Ask a running Ray for the current view. Show it in the Line pane and compatible terminals such as Kitty. Other terminals get the temporary file path. |
| `help [WORD]`, `quit yes` | Show command help or explicitly close the whole session. |

- **A word that lacks something asks for it.** `state` asks for the body, the property and the value, and the first letters are enough for an answer. A click on a body answers as well. An empty line or Escape ends the question.
- **An empty line repeats** the last command. Tab completes words, bodies, places, properties, settings, conditions of a filter, and files folder by folder. If there are several, it shows them. In the window, the rest of a word stands in gray behind the cursor as soon as only one fits, and Tab takes it. There, the answers to a question can be clicked.
- **Short names go from where one is.** At `p4`, `at m1` means `p4.m1`, `why water` is the water of `p4`, and at `p12` `go coast` is its coast. `.` is the body itself, `..` what it circles, and `/` goes on from there: `at ../p12`, `why p4/m1.mass`. A whole name means the same everywhere and comes first. If a short name fits twice, the line says so and does nothing. The prompt shows where one is, such as `p4 >`, and nothing at the star.
- **The history is a script.** Clicks and answers stand in it as whole commands.
- **Ray's own commands** go through one door: `ray turn 90`. A word that is not one of the above also goes there by itself, such as `scene NAME`, which starts Ray. So neither side has to ask before it takes a new word.
- **A stated value overrules its cause.** The answer names what it no longer follows from, and what else changed for this body and for the one that Ray shows.
- **Names from Unix** stand for words of ours: `ls` for `list`, `cd` for `at` (alone, it goes to the star), `pwd` for `where`, `cat` for `values`, `man` for `help`, `history` for `list history`, `exit` for `quit`. The history shows what was typed, and a script gets the full word. `clear` is a word of Ray, and so is `find`, which searches its source there as `ray find`. Ctrl+L empties the view of the history, and nothing else changes.
- **A list can be clicked.** Each row of `list` stands for a command, such as `at p4` or `load 1797`. Its names are those that Tab offers for the same thing.
- **A tree** gives a line to each star, planet, moon from 1,000 km in radius, and ring that takes a tenth of the light. Smaller ones are one line with their number, and a click there or `tree -a` spells them out. The large moons of the Sun begin at 1,350 km, and the next smaller one has 790.
- **A search** such as `grep ice`, `grep ring` or `grep liquid` says where it found the text and hides nothing. It ignores the filter.
- **Many systems at once:** `find class=rock air sea<.2 warmth>270` looks through the seeds from 1 to 1,000, and `find 5000 lakes` through more. The conditions are those of a filter, and `star.class=G` asks about the star. A row of the answer leads to that body in its system, as `seed 65 p10`. [kinds.txt](https://github.com/splativerse/bodies/blob/main/system/kinds.txt) gives names to conditions, such as `lakes`, and `find kinds` counts them all.
- **A filter** has conditions such as `class=ice`, `mass>1` and `air`, in the usual unit of a value. A name alone means that a body has some of it. A word such as `ice` finds `ice and rock` too, unless a body has just that word. The table leaves out what the filter holds back.
- **Filter and position belong to the view.** Everybody sees the same, and `undo` leaves them alone.
- **A snapshot stays as it was.** `snapshot p4`, `state p4.mass 30`, `snapshot p4` leaves before and after below each other. The picture stands between the lines in a terminal that knows [kitty's graphics protocol](https://sw.kovidgoyal.net/kitty/graphics-protocol/), which the program asks for at its start. Elsewhere come a table and the path of the file. The files last as long as the program, unless `> FILE.png` keeps one.
- **A script** ends with code 1 if anything in it was refused.
- **Interrupting input** with Ctrl+C clears the line and cancels a pending question. In the Navigator entry Ctrl+C still copies selected text. An interactive `quit`, `exit` or terminal Ctrl+D gives a reminder. Type `quit yes` to close the session. Scripts piped to standard input retain bare `quit` and `exit`.

## Who holds what

- `ray_line` holds the seed or file, what was stated, the body one looks at, the order and the history. It runs the generator for each change.
- Navigator keeps selection, camera and browse history in each window. **Open p4** sends `at p4` to the session. All connected windows follow the new local focus. The folder [figure](../figure) draws the figure, and `--plates FOLDER` names pictures for its squares, one `ID.png` for each body. They may arrive later. The folder can hold one folder for each system, named by its number, and more of them for the same system in another state: `190` and `190-mass-0.6`. Each has a `system.jsonl` that says how the bodies were, and a picture shows as long as its body is like that, to 1 %. With `--plate PROGRAM`, `plate` of bodies draws the missing ones after each change, the body that Ray shows first.
- If a window or Ray ends, the rest stays, and the next command for Ray starts it again. If `ray_line` ends, its windows go with it.

## What it remembers

Use `get KEY` to inspect a preference without prompting, `set KEY VALUE`
to save it and `unset KEY` to remove its override. For example,
`get exposure`, `set exposure fixed -1.5` and `unset exposure`.
Use the same verbs for `cache.limit`, `cache.reserve` and `cache.target`
when the launcher registers the cache tool. Tab and `list settings` expose
the available keys. A successful result includes `details.property` with
`key`, `scope`, effective `value`, `source` and the nullable `saved` value.
See the [session contract](https://github.com/splativerse/splativerse/blob/main/programs/README.md#read-and-change-settings).

`~/.config/splativerse/navigator` holds what lasts from one time to the next, a name and its value on each line:

```
mode dark                # dark, light, or desktop
lines summary            # quiet, summary, or all: how much the line prints
exposure eye -1          # eye, camera or fixed, and stops
mapping near-infrared    # a file in the folder mappings
panes Figure Line        # those that are open
```

- **`set mode light`** does the same as an edit, and a control in a window sends just this line. `set` alone shows all, and `set mode none` forgets a value. The line writes the file soon after a change.
- **Two more lines, `arrangement` and `window`,** say where the panes and the window are. Qt writes them, and they are not for people. Without them all stands as at first.
- **Whoever edits the file loses nothing.** A line that is unknown or wrong is named with its number, does not count, and stays. So do remarks. An edit made while the navigator runs stays too, and counts from the next change on.
- **Ray receives saved settings on launch.** Fresh scenes also get the exposure. When a camera is restored or transferred, it brings its own exposure. Older renderers receive the exposure modes they support.
- **Terrain preferences apply on the next Ray launch.** `set land-memory 750` allows 750 decimal MB of system RAM for unused tiles, `set land-wait 200` sets the initial wait for more detail in milliseconds and `set cover-wavelets on` enables cover detail. Use `none` to inherit Ray's launch environment again. These values belong to the Navigator profile. Use `cache config` for shared storage and prediction budgets. `get cache.ram` reports the producer's sampled host memory limit. `get cache.vram` reports the GPU allocator limit. For example, `set cache.ram 6GiB` changes the next admission check without restarting Ray.
- **Nothing about a system stands there.** What somebody stated goes into a file with `keep`.
- **Another folder:** `--settings FOLDER`, or `SPLATIVERSE_SETTINGS` in the environment. The tests use it always.

### Optics and motion

Open **optics & light** beside **spatial**. The controls above the
spectrum use the same commands as the session prompt and programs.
For a comparison, enter `go p12 coast` in system 190, look toward
the star, then switch between **Clear**, **Eye** and **Lens**.

| Control | Example | Effect |
| --- | --- | --- |
| Optics | `set optics eye` | `clear` keeps the original view. `eye` adds soft glare around a visible star. `lens` adds rays and internal reflections too. |
| Wet lens | `set wet-lens on` | Liquid drops or emerging from water can leave beads on the view. Works independently of the profile. |
| Windscreen audio | `set windscreen on` | Enables wind rush and rain impacts when Ray has audio support. |
| Pointer ease | `set pointer-ease 6` | Smooths mouse look and orbit over 0–20 ms. The default follows Ray's local preference. |
| Clock blend | `set clock-blend 148` | Sets the interval for intermediate sky frames during sphere playback, 0–200 ms. The playback rate stays the same. |

Optics starts clear. Both switches start off. These settings leave
[spectral mappings](#mappings) and exposure alone. Navigator sends saved
optics and audio choices to compatible renderers at startup and on scene
changes. Use `whereami` to compare requested and active optics. A landscape
camera with zero aperture can show the effects. Unsupported views stay
clear and dry.

For either motion control, enter whole milliseconds or use the arrows.
Zero disables smoothing. Step below zero to restore **Default**, or use
`set pointer-ease none` and `set clock-blend none`. A saved clock blend
takes precedence over `SPLATIVERSE_CLOCK_BLEND_MS`. Without either, the
session uses 148 ms.

### Mappings

A mapping says which light becomes which color, in nanometers. It is a file `NAME.mapping` in the folder `mappings` beside the settings:

```
; what follows a semicolon is a remark
(mapping near-infrared "Near infrared, compressed"
  (note "The long end stays red.")   ; a sentence for people, if you like
  (range (from 700 1000) (to 450 640)))
(mapping vegetation "As satellites see plants"
  (band (at 850) (width 100) (falloff 20) (to 610)))
```

Five come along in [mappings](mappings): `eye`, `near-infrared`, `vegetation`, `titan` and `h-alpha`. Nothing writes over them. One in one's own folder with the same name stands before them. A file with a fault is left out, and the line names the file, the line and the word. The windows get all of them as data. Optics & Light previews the incident spectrum. Use `whereami` for the profile Ray actually applied.

The Light editor can preview a draft while the session publishes the
last saved profile to Ray. Try these commands in order.

```text
set mapping vegetation
mapping copy vegetation forest
mapping forest band 1 at 860
mapping save forest
set mapping eye
```

The requested profile remains `vegetation` until the save. The session
publishes the validated definition under `spectralProfile` without local
paths. For one continuous range within 300–2,500 nm covering all three
display primaries, the session evaluates the inverse range at 610, 549
and 465 nm. It sends `emissionWavelengthNm` in red, green, blue order.
A reversed output range reverses the ordering of the samples. Drafts,
bands and partial ranges never supply replacement centres. The default
`eye` keeps the ordinary visible rendering path.

A compatible Ray can show ground emission at these wavelengths on bare,
airless thermal terrain with fixed exposure. The diagram still shows
light from the star. Ray reports the active mapping and any fallback
separately. See [recording and comparing profiles](https://github.com/splativerse/splativerse/tree/main/programs#compare-camera-and-spectral-settings).

The word `mapping` changes them:

| Word | What it does |
| --- | --- |
| `mapping NAME band 1 at 860` | also `width`, `falloff` and `to`, several in a row if you like |
| `mapping NAME range 1 to 450 640` | or `from` |
| `mapping NAME add band 700 40 10 610`, `add range 700 1000 450 640` | at, width, falloff, to, or both ends of from and to |
| `mapping NAME drop band 2` | or a range |
| `mapping copy NAME [NEW]` | a copy to change |
| `mapping save [NAME]` | writes it, the chosen one without a name |
| `mapping rename NAME NEW`, `mapping remove NAME` | for one's own |

An edit of one that comes along makes a copy, such as `vegetation-2`, and that one is looked at from then on. An edit counts at once, and `save` writes `NAME.mapping`, whole or not at all. What else stands in a file stays word for word. A file with a fault, or with remarks in the mapping that would get lost, is not written, and the line offers another name. `undo` takes back each of these steps, `remove` and `save` too, unless somebody has changed the file since. What is not saved stays for the next time, as `NAME.draft` beside the mappings.

## What Ray shows

[`looks`](https://github.com/splativerse/bodies/blob/main/looks/README.md) turns a body into a scene file for Ray. The adapter reports unavailable features and any substitute ground. Eligible dry surfaces share broad relief with Standpoint. A body with a sea has the place `coast`, a dry one `surface`. The line passes the engine's declarations to `looks --ray-forms` when available, so Bodies can register adapters such as surface gravity. Older versions of `looks` receive `--can`. A Ray whose `--forms` name `distant` with a `light` of its own and `far-lights` can draw a sky. It gets the other bodies of the system and [made-up stars](https://github.com/splativerse/bodies/tree/main/neighborhood), and there is one more place then, `night`. Giants have the place `orbit` with such a Ray, and none with another. A Ray that lists `bare` and `ice` for `planet` leaves out the plants where no water is liquid. `--plate` unrolls the bodies that look larger than a point. `go p12 coast` starts Ray with that file, or opens it in the Ray that runs. `--shown p12` names the body whose values are told after a change before anybody went to one.

For an attached camera, Navigator uses `scene-view FILE TOKEN` when
Ray advertises it. The transformed camera travels with the scene so
Ray can apply it before drawing. The session still requires a restore
receipt and a matching rendered view before saving. Older renderers
receive the pose in a separate command after the scene opens.

A direct clock jump also uses `scene-view` if the last rendered camera
reports `distant.focusSubmitted` and both epochs are known. The pose stays
in world coordinates. This lets Ray start with the chosen lens and
decide whether the first frame can reuse the previous exposure. The
new scene supplies its own physical clock, lighting and distant objects.

After an edit, only a changed scene is reloaded. On the same ground,
Navigator asks Ray for the last rendered camera with `view-sample`.
The scene path and physical epoch must match. Once Ray accepts the
replacement scene, `restore-view` transfers the camera and local track
time. The replacement owns its own epoch and terrain. Automation waits
for confirmation of the restored frame. Only an explicit `copy-address`
or F3 writes an address to the clipboard.

If the ground changes or the renderer lacks camera transfer support,
the viewer returns to the last named place. A failed camera sample or
rejected scene leaves the old view open. A failed restore leaves the
new scene open and reports the failure. Both protect the previous save.
Use `go` to open the intended scene again before continuing.

**Any place on a body** can be written as `31.5 N 14 W` or as `31.5 -14`. `list places` and Tab have the last eight of a body. Its hour follows from the same rule as that of the coast: the morning when the sun stands 10.4 degrees high there, and for the orbit 31.1 degrees, or as near to that as it gets on that day. Where that hour would give Ray a wrong light, it is another one near by ([looks](https://github.com/splativerse/bodies/blob/main/looks/README.md#one-star-at-every-hour)). On the ground one looks toward the sun, or on a moon toward its planet if that is up. Where the sun does not rise on that day the picture is dark, and the line says so. From the orbit one looks straight down with north above, as on the map.

For a ground destination such as `go p12 31.5 N 14 W`, Navigator checks
Ray's `--commands` for `goto ADDRESS [LANDING]`. When available, it sends
`goto ADDRESS surface`. Ray resolves the local ground or water level in
the loaded scene. A destination with a specified height, including an
orbit, keeps that height. Restoring a camera after a lighting change
also keeps the original address, even below the reference level.

Older renderers report terrain clearance only from below. Navigator
probes from −1,000 m and places the camera 2 m above land or 30 m above
water. This can miss deep terrain. If the probe yields no height,
Navigator reports the limitation and uses a height of 9,000 m.

Another system (`seed`, `load`) leaves Ray as it is, until `go` names a body of it.

## The window

**A body at the left of the figure is a ball that turns.** Pull it and it goes with the hand. In place of the cross hatching it shows the regions of its climate, its coasts, the edge of the snow that lasts, and lines of latitude and longitude. Giants show their bands. Beside it lies its whole surface in the [Equal Earth projection](https://en.wikipedia.org/wiki/Equal_Earth_projection), which keeps areas true, so the share of a region can be seen. A line on that map marks what the ball shows, a place below the pointer shows on both, and a click or a pull on the map turns the ball there. Rings are surfaces of their own.

The map is a drawer with a handle. It is open for a body that nothing circles, and closed for one with others around it, until somebody decides otherwise: `set atlas closed` and `set atlas-with-others open` do the same as the handle. Below it stand the regions with their share of the surface, from cold to warm: blue for cold, orange for warm and gray between, the same for all bodies. So the sea has no color of its own. A few short sentences say what all this is based on, and `why p12.map` says it at more length. The program [regions](https://github.com/splativerse/bodies/blob/main/regions/README.md) works it out from the climate of the body. The heights are still those of Ray's own planet for every body with ground, and how dry a place is, is not known. A body without air has no regions, and none are made up.

[globe.h](globe.h) holds the ball and the map and knows no window, and [ball.h](ball.h) puts them into the figure.

**A click on a body in the figure keeps a card about it**, the same as in Spatial, with the places to go to. A click on the globe or its map shows the coordinates. On supported ground, **Travel here** sends those coordinates to `go` and **Orbit here** looks down on them. Right-click a point for the same actions and **Copy coordinates**. Dragging only changes the diagram. Ray can supply different terrain at the same coordinates. The path in the first line and the sign for the way up lead there at once, and while the line asks for a body, a click is the answer. Esc or a click beside the card closes it.

A figure that does not fit can be pulled along with the mouse, or moved with the wheel turned sideways or with Shift.

On the flat map a crosshair marks the selected point. Click another point to replace it or click blank space to clear it. Choose **Inspect** on a body card to see its properties. Click a row to ask why. Esc or a click outside closes the inspector.

Drag the divider between the figure and the command line to resize them. Right-click and open **Panes** to change the layout.

- **Move them about** gives each pane a bar to drag it by: to another side, onto another pane as a tab, or out of the window.
- **All on the desktop** takes every pane out at once and leaves the line in the window. The same again brings them back, and "As at first" does so from anywhere.

**`set size 1.5`** makes the letters and figures of the window larger, from 1 to 3 in steps of a quarter, and the line remembers it. Ctrl and +, Ctrl and - and Ctrl and 0 do the same, and so does Ctrl with the wheel over the line. Without the setting the size follows the screen: 1.5 on one with 130 pixels per inch or 2000 pixels of height at a scale of 1. A figure is drawn for its size, and where the pane is too narrow for it, the window grows, and the pane scrolls once the screen is full. All text has one size, and a heading twice that. In between whole sizes the letters have smooth edges, since their stems would be uneven otherwise. Ray's own window stays as it is. In the code, `letters::font()` and `letters::unit()` in [letters.h](letters.h) know the size.

**One pane is the active one, and it alone gets the keys.** A click into a pane or on its tab makes it so, and F6 changes between the line and the pane that was active before it. The active pane has a rule along its top edge and the accent color. In the others the accent is gray: the underline of the tab, the marks in the figure, the prompt and its cursor. A refused command keeps its color. When the figure has focus, the arrow keys scroll it in System and Optics & Light. "State a value" in a menu makes the line the active one, since it asks for something to type. [active.h](active.h) does this for all panes alike.

The three tabs at the top are **system**, **spatial** and **optics & light**. Below the [optics and motion controls](#optics-and-motion), the spectrum shows how the light of the star becomes a picture, at the body one looks at, or at the one that Ray shows while no planet is chosen, with the mappings and the exposure of [the settings](#what-it-remembers) to click on. A click sends `set mapping vegetation`, `set exposure camera 0` or `set exposure eye -1.5`, and dragging along the stops sends one line at the end. [spectrum.py](../figure/README.md) draws it, only while somebody sees it. One can take hold of a mapping there: of a band at its middle, its edges and its corners, of its end above, and of both ends of a range. A label at the hand says the wavelength or the width, and the colors follow at once. The numbers in the table can be typed, and the words at the upper right are those of [the line](#mappings). The line hears one command when the hand lets go. A mark at the name says that it is not saved. Ray receives the exposure and the last saved mapping. The chart can preview edits before you save.

The Spatial pane ([orbits.h](orbits.h)) shows the system in space, with the axes of Ray: x to the right, y up, z toward the viewer.

| With the mouse | What happens |
| --- | --- |
| drag | the view spins |
| click open grid | mark a point on the displayed plane. Esc clears the mark |
| Shift and wheel | raise or lower the grid and mark. A ring indicates an alignment with a visible object. Keep scrolling to move past it |
| reset Y | return the plane to the focus height, keeping the marked X and Z |
| wheel | Zoom around the focused body. In true scale, keep rolling out to see nearby stars. Click **Locked on** or pan to release focus and zoom at the pointer. **Refocus** centres the body again. |
| Shift and drag | Pan across the screen and release focus. |
| Ctrl and drag | Pan along the X/Z plane and release focus. |
| point at a body | a card says what one asks for first, with the signs of the figure: `*` for drawn, `=` for what follows |
| click on it | Keep the [selection card](navigation.md#selection-card). Zoom to fits its extent. System view opens its diagram. Inspect opens a temporary property list. Travel in Ray lists destinations. Esc or a click beside it closes the card. |
| bottom strip | Click a sphere to select it or double-click to centre and fit it. Use the arrows or wheel over the strip to browse a long list. |
| double-click a body | Fit the body, rings and immediate satellite paths in the view. Back restores the previous scope. |
| Ctrl and click on a body | it zooms to the body with what circles it. If that shows already, or nothing circles it, the body itself fills the view |
| Shift and click, anywhere | it zooms out one step: from a body to what circles it, then to what circles its parent, and so on until all shows. It begins at the body below the pointer, or else at the one in the middle |
| right click | what one can do with the body |

The words at the top turn the view to a side, switch between `ortho` and `perspective`, and between two scales. In the true one the outer planets leave no room for the inner ones. In the even one the orbits stand in equal steps, and each keeps its shape and its lean, so two of them may seem to cross that do not. In the true scale the cells of the grid are round in au, or in km around a planet, and a label says how large they are. In the even one dashed rings stand at round distances, bent like the orbits. The view opens on the main group of orbits, so one body very far out does not make the others small.

[Spatial signposts](navigation.md#spatial-shortcuts) point toward nearby
stars and the galactic centre. Among moons, the parent arrow points to
the planet’s host star. In true scale, zooming out keeps a resolved star’s
name and distance on the connecting line until the label no longer fits.
Click a labelled star to select it or double-click to browse that system.
Ray keeps its view. A Spatial report identifies the bottom spheres with
`bookmark` in `places`, distinct from projected `body` targets. Both
include the screen coordinates of the target.

Belt dots show up to 256 members sampled by the provider at the selected epoch (zero by default). Click a dot to inspect its belt, or use `at b1` to fit the belt. Dashed edges alone show the catalogue extent when member positions are unavailable. The link publishes these samples by belt in `debris`, separate from the graph rows in `bodies`. In a Spatial report, `samples` counts accepted members and `dots` counts those inside the pane. `firstMember` gives the first sample’s identity and position relative to its parent in metres. `first` gives the first visible pixel for pointing.

What lies below the plane of reference is drawn fainter. A body is a sign of a fixed size until its true size, beside the orbit next to it, is larger. The bands of a giant are circles of latitude, and a ring lies above the equator, so both turn with the view. **The data do not say where a body stands, nor which way its orbit and its axis lean.** The generator makes these up from the name of the body, the same each time, and prints them ([Where the bodies stand](https://github.com/splativerse/bodies/blob/main/system/README.md#where-the-bodies-stand)). The pane draws what it is told and makes nothing up.

**While Ray loads,** a strip above the history says so and counts the seconds, since Ray's own window says nothing then. It is empty again once Ray shows the scene, and says for a while if Ray refused it or ended. Without a window the line says it in words. Several changes in a row are one load. The line tells it as `{"changed":"loading","to":{"of":"p12","for":0}}`, and at the end with `"done"` in place of `"for"`: `"shows"`, `"refused"`, or how Ray ended.

Qt's docks do this, and the arrangement is remembered. Each pane is a view that sends lines ([panes.h](panes.h)). Ray's picture stays a window of its own, since Ray is a program of its own.

## How much shows

Each command is an entry in the history. A long answer is a summary there, such as `star G to K, p12 light 0.99 to 0.13, water frozen   190 more`, and in the window a caret opens the rest: a table of what changed, with the bodies that matter first. In a terminal the summary ends with `show 12`, which prints it. What a pane does has an entry too, with the name of the pane in front. While a hand drags something, that entry changes, and settings from one pane in a row are one entry.

`set lines` says how much shows, and a right click on the history does the same:

| `set lines` | What shows |
| --- | --- |
| `quiet` | what somebody typed, with its answers, and faults |
| `summary` | also what the panes did, if nothing else is set |
| `all` | also how the view moved, and in a terminal every answer whole |

A script, or `--json`, gets every answer whole in any case.

## Live diagnostics

Use `log` to see both destinations. Each session starts with both off.
The terminal, Navigator and Ray palette control the same settings. Use
`help log` or Tab to discover the options.

| Command | Effect |
| --- | --- |
| `log level warn` | Show warnings and higher in the consoles. Keep the current source filter. |
| `log console on ray` | Show renderer events at the current threshold. Omit the source to show all. |
| `log console off` | Silence live diagnostics. Keep file logging active. |
| `log file startup debug shaders` | Append shader diagnostics to `logs/startup.log` under the output directory. |
| `log file off` | Close the file. |
| `log off` | Stop both destinations. |

Levels run from `trace` through `debug`, `info`, `warn`, `error` and
`critical`. `log level off` silences the console. A file inherits the
console threshold when opened without a level, initially `info`. Later
console changes leave it alone. One file can be open at a time. Use a name
of up to 64 letters or digits with internal underscores or hyphens.
The base directory is `SPLATIVERSE_OUTPUT`, defaulting to `output`.

Choose `session` for selection, commands and state changes, `graph` for
query status, `program` for automation, `ray` for the renderer, `shaders`
for compiler messages, or `all`. Older renderer messages without a recognized
severity prefix generally appear at debug. File output uses spdlog in append
mode with local timestamps. Logs can include paths and refusal details.

The optional live feed adds `{"diagnostic":"..."}` events to sockets and
`--json`. The separate `--log FILE` switch continues to record the original
event stream. Neither switch changes the answers to commands.

## Inspect a selected site

Pick a point on the map or globe and choose **Inspect site**. The
crosshair stays in place and Ray keeps its current observer. The same
action is available in the session as `site p12 31.5 N 14 W`. Run
`help site` for the accepted coordinates.

The request uses the browsed system, including a neighboring host and
any edits, at the session clock. It samples a point at zero height
above the reference radius. Whole-body sea fraction and pressure give
context. A partially covered world needs a shoreline provider before
it can say whether the point touches water. Where coverage is certain,
the report can include the reference phase and material properties.
Missing inputs and unsupported sites remain explicit.

### Compare a point with its surroundings

Opening a map with partial sea coverage asks the sampler for its schema
once per session, in the background. The card and context menu offer
**Sample 100 m radius** when both `ray.terrain.sea-covered` and
`ray.terrain.wet-share` are registered. **Inspect site** stays available
while the check runs and with point-only providers.
The point stays selected. Try the same comparison on p12 in the
retained system 190.

```text
site p12 27.694 -86.873
site p12 27.694 -86.873 within 100
site p12 27.694 -86.873 within 100 filter 16
```

`within` gives the radius in metres. The probe measures the center
and one point each east, west, north and south at that distance.
`filter` sets the terrain sampling width in metres, default 2. Both
distances must be finite and positive. Changing the filter can change
how many points touch sea at a shoreline. Two wet samples out of five
say nothing conclusive about the fraction of the disk under water.
The measurements describe the projected terrain. They exclude lakes,
local phase changes and clearing overrides.

Run the first command for local gravity, material or incident flux.
Point-only providers return `unsupported` for a footprint. With a
configured terrain probe, `sample.targets[0]["ray.terrain.wet-share"]`
holds the share of wet samples from 0 to 1 or a status and a reason.
`sample.shoreline.points` holds the five measurements on success. An
absent probe leaves the fact out. If the sampler cannot measure the
requested footprint, the report retains the other available facts and
omits unconfirmed shoreline measurements. To enable it, install Ray's
`wind_fetch` beside Ray when using `splat`, or set
`SPLATIVERSE_TERRAIN_PROBE` to its absolute path for `ray_line`.

### Inspect exposure and potential drainage

End a footprint command with `landscape` to request a terrain grid from
the Bodies sampler. Use a positive radius. The optional filter precedes
`landscape`. On a world with a partial sea, the terrain probe must support
batched footprints. Try these commands in system 5158.

```text
site p3 22.6957669 -151.4135428 within 960 landscape
site p3 22.6957669 -151.4135428 within 960 filter 8 landscape
```

Read the grid spacing separately from the filter width. When the sampler
reports liquid depth at the centre, the landscape line shows depth and
bed grade in place of sky and drainage estimates. Depth is measured from
mean sea level to the surveyed bed and excludes waves and tides. Bed grade
is rise divided by horizontal distance, so it can exceed 1. At the
shoreline, a measured depth of 0 m makes submerged bed grade inapplicable.

On land, sky view is the
fraction of upper sky visible to a horizontal receiver, weighted by the
cosine of incidence. Primary incidence is the projected fraction of direct
light from the main star at the session epoch, accounting for slope and
the surveyed horizon. For zero incidence, the sampler can distinguish
terrain shadow, a star below horizontal and a slope facing away.
The calculation excludes atmospheric losses.

The catchment area estimates how much of the grid could drain through
the centre. A truncated catchment reaches the grid edge and may extend
beyond it. Follow the potential route from the centre to a sea cell or
the survey boundary. Spill depth gives the rise needed to fill a depression
at the centre to its outlet. These estimates alone cannot establish
whether any liquid is present.

When the sampler includes `bodies.regolith-depth`, read **Loose layer
depth** for its estimate and absolute uncertainty, both in metres.
An explicit `uncertainty 0 m` differs from `uncertainty unknown`, which
means the bound was null or omitted. An unavailable estimate shows its
status alone. A sampler without this observation adds no line. Check
`sample.targets[0]["bodies.regolith-depth"]` for the provider, method,
validity and any reason for absence. The provider defines which changes
the bound covers. Try these two survey radii at the same point in
system 17305 with the terrain probe available.

```text
clock set 36000
site p2 39.283839900789 -70.953190735745 within 32 filter 2 landscape
site p2 39.283839900789 -70.953190735745 within 64 filter 2 landscape
```

To test whether loose material could start sliding under stated conditions,
declare a circular survey on a planet or moon. Here is a trial in system
5158 with the terrain probe available.

```text
seed 5158
state p3.loose-latitude 22.7011208 degree
state p3.loose-longitude -151.4149915 degree
state p3.loose-radius 125 m
state p3.loose-depth 0.25 m
state p3.loose-friction 0.15
state p3.loose-resistance 0.02 m/s2
site p3 22.7011208 -151.4149915 within 32 filter 2 landscape
```

**Stated material** shows the assumed depth, the downslope acceleration
remaining after friction and resistance, and whether motion could begin.
This static test leaves the terrain unchanged. The declared disk stays
fixed on the body. The whole footprint must fit inside it. Each material
assumption is optional. An unknown depth leaves onset unknown, while a
stated zero depth rules out loose material moving even if friction is
unknown. The separate **Loose layer depth** estimate supplies no defaults.
Read `bodies.loose-depth`, `bodies.loose-friction`, `bodies.loose-resistance`,
`bodies.slope-excess` and `bodies.loose-active` in `sample.targets[0]` for
the survey evidence and any reasons for unavailable results.

For comparison, set `state p3.loose-friction 0` and
`state p3.loose-resistance 0 m/s2`, then repeat the same `site` command.
At this slope the excess acceleration rises from zero to about 0.396 m/s²
and the result changes from `onset not indicated` to `onset possible`.

Run `tool site-report` for the north-up height map and horizon profile.
The gold marker follows the primary at the sampled clock time. A chevron
points above or below the chart when the star is outside its range.
After changing the clock, repeat the `site` query for a new observation.

The sampler receives `--with=landscape` only for this request. Check
`sample.targets[0]["bodies.landscape-spacing"]` for grid support and
the individual observations for units, methods and reasons an estimate
is unavailable. Older samplers can still answer ordinary site requests.

### Compare the plants in a footprint

With the optional biosphere providers installed, start `./splat 17305 --with biosphere`.
Select a point on the p2 Standpoint map and choose **Sample 100 m radius**.
For a reproducible dry centre beside the water, use the same command from
the session prompt.

```text
site p2 39.2745271 -70.9218431 within 100
```

The seasonal estimate lists the two most abundant lineages in each
layer when available. Each row gives the provider's growth form, projected
cover as a percentage of the footprint, a modeled height if a growth stage
passed, and the full lineage ID. Use the ID to recognize a lineage at
another site. Ground and canopy can overlap. The two leading shares can
also sum to less than the layer total when other lineages are present.
A sterile site can report zero cover. An unavailable estimate gives a reason.

The full member list stays in `sample.targets[0]["life.cover"].members`.
See `sample.targets[0]["life.growth"]` for the provider's growth assumptions,
shapes and rejected stages. The terrain filter controls local detail.
Seasonal climate can have much coarser support.

### Read the site response

Session clients can read `entry.details.site` for the system, host,
body, clock, selected frame, whole-body properties and full `sample`
response with units and provenance. `sample.reality` identifies the home
catalogue or seed and its selected generator parts. `sample.revision`
identifies the resolved rows of the browsed system before the temporary
site anchor is added. Moving a selection keeps that revision. Editing
the catalogue can change it. The session checks both identities,
`radius` and `resolutionM` on return.

The sampler confirms the inspected site separately in `sample.anchor`.
Navigator checks latitude, longitude and height against the requested
frame, including the signed meridian at 180°. A mismatch or missing
advertised anchor rejects the observation and preserves the previous
report. `site.anchorStatus` is `confirmed` on a match. A legacy provider
without the extension or an echoed anchor can still supply readings,
marked `unconfirmed` in the result and flagged in the command reply.

Use a Bodies build whose sampler
accepts `--reality`, `--revision` and `--resolution`.
The sampler defaults to `sample`
beside the configured generator. Use `--sampler FILE` for another
installation. Use `survey` for the terrain under the live camera.

### Compare a selected site with the displayed map

`site.mapCell` describes the Standpoint category at the centre of the
selection, even for a footprint. `status` is `available` or `missing` with
a reason in `none`. A missing map leaves the physical sample intact.
The map uses simplified region boundaries. A shoreline can cross a cell,
so use the terrain observations for local wetness.

For an available cell, `layer` identifies climate, relief or general
regions. `letters` and `words` identify the legend entry. `color` gives
its dark-theme hex color before night stripes or HUD blending. The
720 × 360 grid starts in the southwest. Columns run east from 180° W,
rows north from 90° S, both numbered from zero.

Ray receives a `.scene.standpoint.json` sidecar with `body`, `layer` and
the explicit scene `epochSeconds` when set. In `regions.indices`, decode
the Base64 bytes and read `row * width + column`. This byte is the
cell's `index` into both `regions.classes` and `regions.palette`.
For a saved copy, run `tool site-report` after the inspection.

## Survey the terrain

With a supported ground scene open in Ray, choose **Explore → Survey ground below Ray**
in System or Spatial. The menu names Ray's body even when another body
is selected. Use **Open report in browser** in Session to read the report.
The same action is available as `survey` in a session client or a
`.splat` program. Ray samples the ground directly below its live camera
and 100 metres away in the four cardinal directions. The terminal prints
the relief, camera clearance and path to an HTML report. Programs wait
for the report to finish. Each run creates a new file in
`$SPLATIVERSE_OUTPUT/reports` (default `output/reports`).

The `survey` event contains the body ID, system, host, live camera,
terrain samples, `reliefM`, `clearanceM`, graph properties, provider notes
and absolute `report` path. Relief spans the five sampled heights. Camera
clearance uses static water or filtered ground. Read `terrain.walkSupport`
for physical contact, including its source and eye clearance. Over water
`terrain.center.waves` gives the submitted displacement and slopes, with
a status explaining missing wave data. The report separates measurements
of the rendered terrain from body-wide graph estimates. Generated scenes
can use substitute terrain and a different reference radius.

When preparing a scene from a saved catalogue, Navigator passes its
`kept` header to the scene provider. Surface workers can then use the
saved climate inputs for local placement. Seed-generated catalogues
continue to draw values from their seed.

The session indexes the 64 most recently used scene recipes by digest
and remembers 256 large assets for reuse across scene changes. Identical
immutable files share disk blocks where hard links are available. Previous
scene files remain readable until exit, including after an index eviction.

When Ray supplies accepted surface placements, **Surface entities** shows
the closest one found below the observer. Expand another group to compare
a plant or fragment with its neighbours. Heights, phase, dimensions,
lineage and parent IDs come from the provider. A record can be hidden by
terrain or vegetation. Pointing at an object does not select it here.

Read `survey.terrain.surfaceStream.nearby` in the event log. Ray checks
loaded, full-detail regions within 16 nominal chart metres. This radius
is independent of the five terrain probes. Distances measure separation
along the unfolded charts and ignore height. They can differ from ground
distances. Each result identifies the region that owns its coordinates.
`groups` holds the closest accepted entity per provider label and
revision. `nearest` is the first of those results.

Check `complete` before concluding that a group is absent. At a cube
corner (`cubeVertex`), three regions meet. Ray compares the direct route
to each neighbouring face with the route across the third face. The
report can show a complete search when Ray checks all three regions.
Older versions may report incomplete coverage even with three pages
searched. A missing page, unavailable measurements or more than 16
groups can also leave the search incomplete. The search never starts a
generation job. Even a complete search describes only accepted placements
within the disk.

**Camera region** shows counts and a digest for the single region below
the camera. Its own `surfaceStream.nearest` can differ from the closest
entity across the boundary. Older renderers supply only this local
result. A scene without a stream still yields a terrain survey.

Surveying requires a matching body in the current system. Return to that
system if browsing elsewhere. Missing terrain, a changed scene, a timeout
or a write failure produces a refusal.

## Walk the live graph

Use `graph walk` for the current body, `graph walk p12` to visit a sheet
without moving focus, or `graph walk p12 orbit` to inspect a single fact.
Paths, parents and children refer to the loaded system. A changed value
reports its current origin. Body rows open related sheets and supported
properties link to `why`. These reads work while a graph host query runs.

After landing, use `graph walk here` or `graph walk here flower`. This uses
the same live scene, clock and terrain checks as `survey`, without writing
a report. The whole page lists accepted records. The smaller ground window
counts trials and rejected candidates by reason, then separates admitted
roots represented by stands, distance taper, worker budget cuts and
individual records sent to Ray. The nearby search can cross page edges.
An incomplete search can miss groups. A placement can be out of view.
Older workers may lack the breakdown.

Send the same line to the command socket. The completed body entry has
`entry.details.walk` with typed properties. A ground lookup produces an
asynchronous `walk` event after the initial command entry finishes. Wait
for that event or a refusal. Its form filter narrows the text. The JSON
retains all reported groups, detail counts and nearby records for context.
Both sockets receive results. Only the command socket takes commands.

## Run a session without a terminal

Use `ray_line 190 --headless --socket "$XDG_RUNTIME_DIR/splat-control" --watch-socket "$XDG_RUNTIME_DIR/splat-watch"` with a built Bodies checkout. Use fresh absolute paths in a private directory. The command socket is required. A service ignores standard input and keeps running when its last client leaves. It skips startup windows and automatic drawing of missing thumbnails. An attached controller can still launch windows. Use `quit yes` on the command socket or send SIGTERM to stop it. A failed client command leaves the service running. Add `--json` for events on standard output.

When the application provides `--graph-host FILE`, use `graph schema`, `graph path ID`, `graph resolve ID` or `graph inspect ID.PROPERTY`. The host runs its graph subcommand against the session's `--profile` (default `local`). A read leaves the current system and Ray alone. One query runs at a time with a 20 second deadline. Reconnecting clients receive the latest `now.graph` object including the profile, pending status and any query, result or error. Changes arrive as `changed` events for `graph`. Other generation commands can still block.

## Observe a session

With `--watch-socket FILE`, a local client receives the same initial `now` snapshot and subsequent events as the command socket below. Read the snapshot first. Its `at` is the browser selection. Ray's actual view can change independently. The stream may include history, typed commands and local paths. Share it only with trusted clients on the same account.

Start with `now.session`. Replace it with `to` on each `changed: session`
event. The default clock is `{"seconds":0,"paused":true}`. An explicit
instant also includes `"explicit":true`. In that mode a live pose must
report a matching `epochSeconds`. An earlier camera is discarded when
the clock changes. Travel duration and animation tracks remain local.

While browsing time advances, `session.clock` carries `paused: false`
and `speed`. A configured non-default speed remains visible after pause.
Apply each `changed: motion` event as one sample. Its `to` object holds
`clock` and three fields keyed by body ID. Merge `positions` into the
displayed `place` fields and replace `illumination` and `debris`. The
provider supplies all three at the same instant. Fresh clients still
receive complete rows in `now.bodies`. A site report keeps the epoch at
which it was requested even if playback advances.

When Ray supplies a live camera, `session.pose` includes `sample: live`,
`scene`, `frame` (`world` or `scene`), `position`, `forward`, `up` and
`focalLengthMm`. A planetary view can also include an address and angles.
For generated bodies, `session.system` is the seed or catalogue filename,
`host` is `home` or a neighbor identifier, and `body` identifies the body
in that system. These describe the rendered scene even while browsing
elsewhere. Standalone geometry and crossings omit body context.

During loading, after disconnect, and with older renderers the session can
contain just the clock. Treat a missing pose as unavailable. Follow controls
the map marker in `now.observer` independently. A live pose provides no
guarantee that a frame completed. Use the checkpoint events for that.

The only request on this socket is the six bytes `frame\n`. Wait for a JSON line with `frame` containing a temporary PNG path or `frameError` containing a reason. Other events can arrive first. The reply goes only to the requester. A capture reads the current renderer image, which can differ from the window decorations or overlays. It never opens Ray or changes the camera. Readback can stall the GPU, so the session allows one outstanding capture and at most one start per second. Copy needed images promptly. Only the four most recent captures are kept until the session ends.

Other input disconnects the observer. Reconnect for a fresh snapshot after falling behind. The command socket remains a separate, fully interactive endpoint for the local user. An observation socket restricts the commands on that connection and provides no isolation from other programs running as that user.

## Over the socket

A line that a pane sends begins with `@` and its name: `@light set exposure camera -1`. The line cuts that off, and the entry says that nobody typed it.

`--socket FILE` says where others can connect. Without it, the file lies in the user's runtime folder, and only that user can open it. In go lines of text, the first of which may be `hello NAME`. Out comes one JSON object on a line for each change:

```json
{"now":{"settings":{"mode":"dark"},"mappings":[],"seed":"190","at":"star","sort":"well","filter":"","passing":null,"from":0,"stated":{},"about":[],"bodies":[],"history":[],"prompt":"","asks":"","options":[],"worlds":{"p12":["coast","orbit","home"]},"signs":[],"paints":false,"plates":"","running":false,"loading":{},"shown":""}}
{"line":"at p4","from":"navigator"}
{"changed":"at","to":"p4"}
{"prompt":"state which body?","asks":"body","options":["star","p9"]}
{"said":"p4.mass: 0.03571 earth, drawn -> 2 earth, stated","from":"terminal"}
{"refused":"There is no body p99.","from":"terminal"}
{"picture":"/tmp/.../1-p4-dark.png","of":"p4","text":"the same as a table"}
{"said":"Ray has crashed.","from":"ray"}
{"ray":"any line of Ray's output, which neither the terminal nor the window shows"}
```

An early connection can see an empty `bodies` array and a `now.startup`
object. The same object arrives in subsequent `startup` changes. Its
`system` is the requested seed or file name and `target` is the initial
body ID, if supplied. The optional `scene` phase follows the system data.

```json
{"changed":"startup","to":{"phase":"system","system":"kept-190.jsonl","target":"p12"}}
{"changed":"startup","to":{"phase":"scene","system":"kept-190.jsonl","target":"p12"}}
{"changed":"startup","to":{}}
```

An empty or absent `startup` means the session has finished preparing the
initial data. Track `loading`, `running` and `shown` separately for Ray.

After startup, `now.preparing` identifies an active provider request.
For `go`, `at`, `near` and `seed` it can include a simple target ID.
An empty object ends the request. Ray may still be loading the scene.

```json
{"changed":"preparing","to":{"command":"go","from":"navigator","target":"p12"}}
{"changed":"preparing","to":{}}
```

Around all that a command says stands its entry, once when it begins and once when it is done. `now` has the last 400 of them as `entries`:

```json
{"entry":{"id":2,"by":"","command":"state star.mass 0.6 sun","done":false},"from":"terminal"}
{"line":"state star.mass 0.6 sun","from":"terminal"}
{"said":"star.mass: 3.306e+05 earth, drawn -> 1.998e+05 earth, stated\n...","from":"terminal"}
{"entry":{"id":2,"by":"","command":"state star.mass 0.6 sun","done":true,"summary":"star G to K, p12 light 0.99 to 0.13, water frozen","more":190,
 "details":{"columns":["body","value","before","after"],"rows":[["star","class","G","K"]],"first":11,"bodies":16}},"from":"terminal"}
```

`by` is the pane, or empty if it was typed. `command` has whole names, so that it means the same from everywhere, and `typed` is what somebody wrote if that was shorter. The same `id` again changes an entry. Of the `rows`, the `first` ones matter most. Instead of them, or beside them, `details` can have a `text` and `commands` to copy. If rows stand for commands, `clicks` has one for each. An entry can also have `notes`, `refused` in place of a summary, `open` if its details are what one asked for, and `view` if it only moved the view.

A line that begins with a tab asks what Tab would make of the rest. Only who asked hears the answer: `{"completed":"at p4","of":"at p4","offers":["p4","p4.m1"]}`. `of` is the text that was asked about, since somebody may have typed on. Without `offers`, there is only one way to go on, or none if nothing was added.

`now` comes once, to whoever connects. `--json` prints the same lines on standard output.

## A tour with the real Ray

```sh
python3 line/tour.py --plate ../bodies/build/bin/plate --out tour     # one planet of each kind
python3 line/tour.py --only p4,p12 --places all ../bodies/system/kept-190.jsonl
```

It takes Ray and its `tools/explainer` from the folder `ray` beside this repository, or from the folder that `RAY` names. [tour.py](tour.py) goes to every planet and moon of a system, to its surface or coast and into its orbit. It runs the line and Ray on a display that nobody sees, and leaves one picture with all places, `sheet.png`, and `table.md`: seconds until no tile was missing, frames per second, memory of the card, and all that was refused. It ends with code 0 only if every body answered at every place. Whether a picture is right, somebody has to see. `--jobs 2` runs two of Ray at once, which is faster and spoils the frame rates. It needs `kwin_wayland`, `dbus-run-session` and Pillow.

## What ties it to Ray

[ray.cpp](ray.cpp) manages the interactive line’s connection to Ray. It starts `ray --control-stdin SCENE`, writes a JSON array for each command, and reads what Ray prints.

- **Its words:** `ray --commands` lists them, and [ray_words.cpp](ray_words.cpp) reads names, help, and what is a number or a switch from that list. Ray is asked once, when somebody types a word of its own, asks for help, or presses Tab. Whether a command is right is for Ray to say. [test_ray_commands.txt](test_ray_commands.txt) is what a Ray with the commands of 46144b7 prints, for the tests.
- **Its scenes:** Ray finds a scene by its name. The line lists the folder `--scenes` only for Tab.
- The session expects `scene`, `viewpoint`, `goto` and `exposure`. Ray prefixes a refusal with `Rejected scene command:` and confirms a restored camera with `Ray restored view` when it supports `restore-view`.

[prompt.cpp](prompt.cpp) is a copy of the prompt in Ray's terminal, and [letters.h](letters.h) takes its letters from the folder figure.

## Surface and travel limits

`go` jumps to a view. A crossing between stars uses a separate flight
scene. Standpoint profiles describe generated bodies even when there is
no exposed surface. Dry relief can supply both the map and Ray. Ray
uses its own reference radius and adds local detail. Wet worlds can
have substitute coasts. Use **Inspect → Standpoint** or `why ID.map`
to see the available layers and limitations.

## Interrupt a crossing

With Ray showing an unedited home system, browse a signpost in Spatial
or use `near s16-1` in system 190. Check the travel action in System or
Spatial before committing. Follow Ray can stay off.

| Command | Effect |
| --- | --- |
| `cross start [SECONDS]` | Fly from the home system to the browsed star. The default duration is 12 seconds of camera time. |
| `cross stop` | Stop and save Ray's confirmed pose. Esc in Ray also interrupts. |
| `cross status` | Inspect the route and its last confirmed stop or arrival. Use `whereami` for a live sample. |
| `cross resume` | Restore the last interrupted crossing for the current home and graph profile. The launcher accepts `--resume` for this at startup. |
| `cross continue [SECONDS]` | Travel on from the held camera. Select a local view at arrival, for example `go p4.m1 orbit`. |

The session publishes `canCross` and `passage` in snapshots and changes.
A route has a fixed host even if the visitor browses elsewhere. A held
pose can be saved only when the settings directory is writable. Check
the confirmation before quitting. Restoring rebuilds the sky and checks
the home catalogue and provider fingerprint. During validation a client
can see `preparing.command` set to `cross` before a `passage` is available.
Wait for `passage.state` to become `held` and for Ray to finish loading
before continuing. With `--resume --run NAME`, the program starts only
after successful validation.

Each home and graph profile has one `sessions/<key>/crossing.json` in
the settings folder, beside its ordinary `session.json`. The key uses
the original seed or the contents of the home system file. Browsing a
neighbor leaves the departure key unchanged. Stopping in a different
reality preserves the earlier stop, even when both destinations have
the same name.

Only a confirmed stop replaces a held pose. Normal exit and failed
restores leave it intact. On confirmed arrival the session records
`completed: true` before publishing `passage.state` as `arrived`.
The file retains the previous pose for inspection. A completed trip
cannot be resumed. Check for a warning if the directory is read-only.

The default `local` graph profile can still read an older `crossing.json`
at the settings root when the home and provider match and there is no
file for this key. The session leaves that older file untouched.
An incompatible, unreadable or completed save at the new location
blocks fallback to the older file.


### Replacing the shoreline sampler

A replacement may declare its own revision. A shoreline reading with
a declaration must match that provider, revision and unit. The depth
and wetness evidence must describe the same body, location, time and
filter. A point must agree with the covered flag. A footprint must
agree with all five probes. Missing optional readings and explained
unknowns stay distinct from a measured zero. Navigator retains the
previous valid site on a conflicting response. The `site` CTest includes
legacy providers. The application's `tests/physical_contracts.py`
also exercises replacement through the ordinary terminal.
