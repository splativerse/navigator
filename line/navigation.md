# Navigator interaction design

A visitor should be able to find a planet, compare its position with nearby bodies, inspect its surface and return to the same angle without moving the observer in Ray.

## Map of the window

```text
┌ System   Spatial   Optics & Light ─────────────────────────────────────────┐
│ ‹ Back   Forward ›   ↑ Up   Explore   System 190 / star / p12              │
│ 10^n m     1 m    …    p12    …    System    …    Galaxy    …    Reality   │
│                                                                            │
│      Rotatable globe           Projected surface                           │
│             ◉                       +  selected point                      │
│                                                                            │
│      Regional key and source of the surface                                │
│      Selection card       Spatial view    Inspect site                     │
│                           Travel here     Orbit here                       │
├────────────────────────────────────────────────────────────────────────────┤
│ Session output                                                             │
│ p12 >                                                                      │
└────────────────────────────────────────────────────────────────────────────┘
```

The diagram shows p12 after a surface pick. The card stays near the object. Inspecting a property leaves the canvas at its current width.

| Element | Question it answers | Why it earns space |
| --- | --- | --- |
| System, Spatial, Optics & Light | What am I trying to learn? | System describes composition. Spatial shows relative position and scale. Optics & Light shows the spectrum and [controls the view](README.md#optics-and-motion). Preserve the subject across views where data exists. |
| Back and Forward | What did I just visit? | A jump across several levels or to another branch cannot be reversed with a parent link. Only completed visits change history. |
| Explore | What else can I examine? | Offer the session’s system files and the example atlas together. Loading a system replaces the local data. Browsing the atlas preserves it. |
| Breadcrumb | What contains the focus? | Identifiers let a visitor choose an ancestor even when parent and child are the same size. The last name is a label. |
| Ray at … | Where did I leave the observer? | Return to the shown body's local diagram or spatial frame without moving Ray. Back restores the previous investigation. Hide the link in the current frame, the atlas and other systems. |
| Scale | How big is this, and what else is within reach? | Place measured children and visited descendants along a common metre axis. A square marks focus and a hollow circle marks selection. Hover reveals the width. An unavailable scope cannot invent an object. |
| Diagram or spatial canvas | Which object interests me? | Click to select. Double-click to enter. Rotation changes the camera and leaves the selection intact. A prompt asking for a body accepts one click as its answer. |
| Globe and surface map | Where is this point relative to the whole body? | The globe preserves local shape. The projection exposes the far side. A point on the map turns the globe. The context menu scopes travel to the point and separates saved places on the body. |
| Spatial body strip | How can I pick a moon when it overlaps a planet? | Each sphere stays the same size as you zoom. Select it or double-click to fit its system. |
| Spatial grid | Where is this point relative to the focus? | Mark a point with a click. Ctrl+drag moves the view across X/Z. Shift+wheel moves the reference plane through visible objects. Reset Y returns to the focus plane. |
| Inspect | Which properties explain what I see? | Show the chosen body’s properties on request. Click a row to trace its derivation. |
| Session | What actually happened? | Commands and failures remain inspectable after leaving a view. The terminal can drive the same session while this window is closed. |

## Let the visitor follow a question

**Could there be liquid water here?** Choose Planet types from Explore. Select the ocean thumbnail, choose **Inspect**, then click **Surface water** under **Explain**. Read why the climate calculation permits liquid water. Open the planet, compare sea coverage with the projected surface and select a patch. The globe turns to put the patch in context. Choose **Inspect site** to see what the provider knows about that point and which estimates apply to the whole body. The crosshair stays put. Only **Travel here** or **Orbit here** moves the observer.

**Which plants share this patch?** With the biosphere profile active,
select a point on a partially sea-covered world's Standpoint map. Choose
**Sample 100 m radius** when the terrain probe is available. Read the
ground and canopy estimates in Session. Compare the dominant and secondary
lineage IDs with another dry point. A height appears only when the growth
model supports it. See the [footprint example](README.md#compare-the-plants-in-a-footprint).

**What is growing next to me?** On a walk in Ray, choose **Explore →
Survey ground below Ray**. Read the nearest entity in Session, then
choose **Open report in browser** for its identity and measurements.
The survey uses Ray's camera even if Navigator has a different map point
selected. It can also identify a mineral or ice fragment. See the
[regional search limits](README.md#survey-the-terrain).

**What might lie under the ice?** Inspect **frozen** in Planet types.
Surface water is frozen. **Buried water** shows whether the estimated heat
could melt ice beneath the surface. Click that row to see the inputs.
This example uses heat from radioactive decay alone because the model
requires synchronous rotation for its tidal estimate. A known zero would
appear as zero. **Ice inventory** gives the equivalent thickness of all
the water spread as ice across the body. Subtracting the ice shell from
that thickness cannot tell you the depth of an ocean.

Now inspect **ice**. The shell exceeds the model's thickness limit before
melting, so the result reads **unknown**. Ganymede in **Solar system**
shows a different limit where high-pressure ice would form. The
[Bodies model](https://github.com/splativerse/bodies/blob/main/system/geology.md)
supplies the values, units and reasons shown in the inspector.

| Possible melt in frozen | Pressure limit on Ganymede |
| --- | --- |
| ![Inspector showing a possible melt and missing tidal heat](figures/frozen.png) | ![Inspector showing where the model stops](figures/ganymede.png) |

These offscreen inspector examples use the values returned for each
body. A possible melt is a model prediction. Confirming liquid water would require other evidence.

The session runs the same `why` query for both clients. The inspector shows the answer and the log retains the expandable result. An advanced user can run or repeat the command directly. Changing selection clears the previous answer.

## Decide what to remove

A control needs a distinct action. A graphic needs a comparison, measurement or relationship the user can inspect. Remove a second parent button when the breadcrumb already exposes the parent. Keep keyboard equivalents for motor access. The size of a person was useful when choosing a base unit. Once the scale reads in metres a portrait contributes no new measurement.

## Gaps the map exposes

- The scale uses a system reference at 10^12 m. A body diameter and an atlas viewing width mean different things. Label the source of each measurement and avoid implying that an evenly spaced orbit diagram is a true projection.
- The example atlas starts at its own origin. It cannot identify the current Ray camera or place a live observer in the generated star system.
- A selected map point has coordinates. The regional map may use a different surface from Ray. Travel must distinguish the same coordinates from the same terrain.
- A visitor can select a distant destination while the renderer still shows the departure. A travel control needs a visible destination, motion state and cancellation. A loading indicator cannot establish arrival.
- A body without a renderable scene can still be compared. Its missing travel option should explain the missing capability where the user tries to travel.

## Ownership

```mermaid
flowchart LR
    Provider[Bodies or scene provider] --> Graph[Graph query]
    Graph --> Session[Session]
    Session --> Focus[Navigator focus and selection]
    Focus --> Diagram[System]
    Focus --> Space[Spatial camera]
    Focus -->|Inspect| Inspector[Property values]
    Focus -->|Explicit travel| Session
    Session -->|Resolved destination| Ray[Ray observer]
    Ray -->|Frame and camera state| HUD[Optional HUD]
```

A window keeps up to 64 visits. A visit includes the local focus, selection, strip position, graph snapshot and available cameras. Replacing the system or its body data clears history. Continuous zoom and selection do not add visits. The observer and the browsing focus can legitimately differ.

[Compare p4 while orbiting p12](https://github.com/splativerse/splativerse/blob/main/docs/tutorials/inspect-a-planet.md#compare-two-planets-while-holding-orbit)
walks through this separation. The application replays the same actions
with `./splat journey contexts` and checks Ray’s camera throughout.

## Try to break the model

Select p12 at star, then switch to Spatial. Turn the view and open p12. Switch to System, inspect its map and go Back. Spatial should retain the old angle and selection. In the example atlas, open cluster, jump to world and go Back. The result should be cluster even though its parent is arc.

The interaction draws on [desktop mouse conventions](https://learn.microsoft.com/en-us/windows/win32/uxguide/inter-mouse), [linked views in ArcGIS](https://pro.arcgis.com/en/pro-app/3.4/help/mapping/navigation/introduction-to-linked-views.htm), [Blender's Frame Selected](https://docs.blender.org/manual/en/latest/troubleshooting/3d_view.html), [navigation history](https://learn.microsoft.com/windows/apps/develop/ui/navigation/navigation-history-and-backwards-navigation) and [breadcrumbs](https://learn.microsoft.com/windows/apps/develop/ui/controls/breadcrumbbar).

## From a question to a flight

A click on a projected surface chooses a point. The visitor can inspect its region and turn the globe without moving Ray. When the current Ray supports flight, a point on the loaded planet offers **Fly here** and **Jump here**. A jump can also load a different scene. A flight keeps the current lighting, and Ray resolves ground clearance from its own terrain and water. The map and Ray can have different coastlines.

| Activity | In the windows | At the session prompt |
|---|---|---|
| Start at the coast in system 190 | Open p12 and choose its surface | `go p12 coast` |
| Keep track of the camera | Right-click a pane and choose Ray HUD → Maximum | `ray hud maximum` |
| Follow the surface to a point | Choose a point and Fly here | `go p12 32 N 89 W fly` |
| Interrupt the approach | Press Esc in Ray | `ray stop-flight` |
| Keep a return address | Press F3 in Ray | `ray copy-address` |

The terminal is a first-class client. It can steer the observer while the window examines another subject. The command history lets a visitor inspect a gesture, edit its coordinates and repeat it. For example, append `orbit` before `fly` for a view 5,000 km above the point. The camera controls available to the windows come from the renderer's command list. Older renderers keep their direct jumps.

![The maximum HUD partway to 32 N 89 W, with the destination, current position and Esc beside the moving view.](figures/flight.png)

## Find another world like this one

For a search around the system on screen, choose **Explore → Find nearby**
in System or Spatial. Choose a radius, how many stars to check per page,
and optionally a stellar class and object type. Select a result to browse
it without moving Ray. See [coverage and search limits](neighborhood-search.md).

Choose **Explore → Find worlds in 300 systems**. The session shows a table of the kinds supplied by Bodies. Select **lakes** to see the matches and their water, sea fraction, mass and incident light. Open a row to inspect that body. The local system changes and Ray stays where it was. This also works with moons.

```mermaid
flowchart LR
    Explore[Find worlds] --> Counts[Counts by kind]
    Counts -->|Choose a kind| Matches[Matching systems and bodies]
    Matches -->|Open system| Body[System diagram and map]
    Body -->|Select a point| Region[Regional data]
    Region -->|Travel| Ray
```

The terminal can run the same search with `find 300 kinds` and `find 300 lakes`, change the sample size or supply its own conditions. The sample starts at system 1. It is reproducible for the same generation revision. In the current build 10 matches appear for lakes, including p4 in system 23. Its map reports that the air is too dense for the climate model. The lake query describes possible surface water and sea fraction. It cannot establish the presence of a lake at a particular point.

Use **Explore → Planet types** for authored comparison cases. This answers a different question. A sample may contain no hot giants, while the comparison system deliberately includes one.

## Inspect any body

Select **Inspect → Standpoint** in a body card to see what the provider
can describe. In system 190 try the star, p4 and p12. A star has a
photosphere, p4 has a hydrogen envelope and p12 has ground. A belt or
ring describes a population within an annulus. Only some profiles
have surface maps. Opening this explanation keeps Ray in place.

The same query works in the terminal as `why p4.map`. Session clients
can read `entry.details.standpoint` for the profile, available layers,
facts with units, provenance and missing values, and model limitations.
Older providers can return only the map explanation.

## Inspect a surface in both windows

![The unrolled p12 surface and the star's night side](../media/standpoint-night.png)

In system 190 open p12 in System. Open the strip beside the globe if
the map is folded. Night hatching is on by default when the provider
supplies lighting. Right-click either view and toggle **Hatch night on
globe and map**, or use `set night off` and `set night on`. Navigator
remembers that choice across launches.
On both views, each star adds one-pixel stripes wherever it lies below
the horizon. A pair of stars uses opposite slopes. Hover over a place to
see which stars are above it. At an explicit clock time, the stripes
follow each confirmed update. Otherwise the lighting comes from the
displayed scene when available, or from the provider's preview.

When a dry world's climate is unknown or uniform, the provider can
supply elevation bands instead. The legend gives metre ranges relative
to the reference sphere. Colors indicate higher and lower ground within
this world. Compare the numbers when looking across worlds. The globe,
flat map and Ray overlay use the same layer. Night stripes stay independent.

A frozen sea uses the provider’s ice color. A complete sea has no
coastlines on the map, even when Ray can only draw a partial sea.
Unknown coverage leaves the distribution blank. Inspect Standpoint for
the available facts and limitations.

Click the flat map to turn the globe toward a point. A crosshair marks
the selected coordinates even after the pointer moves away. Click a
different point to move it, or click blank space to clear it. The hand
cursor on the globe indicates that you can rotate it. A click on the
globe selects a point without rotating the view.

![A crosshair at the equator on p12 and a card showing the selected longitude](figures/map-crosshair.png)

Travel from the point's context menu when ready. On mapped ground,
**Ray HUD → Standpoint → Show** projects the same region outlines and
night hatching in Ray. Hide it there to compare with the terrain.
Outlines follow a reference sphere. Local relief can differ.

### Moving between scopes

**Up** opens the parent even on a direct visit. **Back** retraces the
visit, including the camera and what you picked. For example, open
**Nearby stars** in System or Spatial. Click a point to read its distance
and temperature. Double-click to open its system. Use Back to compare
another point from the same angle. Ray stays at the original location
until you ask to travel.

The session equivalents are `near STAR` and `near home`. Star IDs belong
to this generated neighborhood. An authored atlas supplies its own
relationships.

### Selection and travel

Right-click in Navigator and enable **Follow Ray** (`set follow on`) to
see the live observer on mapped ground. The arrow shows the position
and heading on the globe and flat map. Drag anywhere on the globe to
turn it through a pole. Picking in Ray also updates Navigator.

**Sync selection both ways** (`set sync on`) links highlights in both
directions. Both switches start off. Picking still sets the command
target when sync is off. An observer
can inspect a neighbor without losing a camera position. Ray can pick
named bodies and visible markers. A surface point comes from the map.

```mermaid
flowchart LR
    M[System map] -->|body and optional point| S[Session selection]
    P[Spatial] -->|body| S
    R[Ray picker] -->|visible body| S
    S -->|sync enabled| H[Window highlights]
    S -->|inspect| V[Property values]
    S -->|explicit travel| G[Resolve a view or point]
    G --> C[Ray camera]
```

In the terminal or either command panel, try these in order.

| Action | Command |
| --- | --- |
| Inspect the selected body | `cat $selection` |
| Inspect one value | `cat $selection.mass` |
| Read the latitude of a map pick | `cat $selection.latitude` |
| Move to the selected point or the body's orbit or first view | `ray goto $selection` |
| Read the live camera and lens | `whereami` |
| Show the projected map | `ray overlay standpoint on` |
| Hide it | `ray overlay standpoint off` |

### One shortcut table

The terminal, Navigator and Ray use the same session dispatcher. Press
the grave accent key for a compact prompt or Shift and grave for the
larger one on a US keyboard. Tab completes and the arrows recall input.
Run `keys` to list session assignments. With Ray open, `ray keys` also
lists its native controls. A session assignment takes precedence in the
viewer. Clearing it restores any native action on that key.

Use `bind F8 cat $selection.kind` to try a shortcut until the session
ends. Pick another body, press F8 again, then use `unbind F8`. The
session resolves the current selection each time. A binding is one
session command, with no shell evaluation. Esc stays available.

For persistent defaults edit `config.json` in the settings directory,
normally `~/.config/splativerse`. A custom directory can be supplied
through `SPLATIVERSE_SETTINGS`. For example, this profile uses F8 for
inspection and starts with the pointer free.

```json
{
  "bindings": {"F8": "cat $selection.kind"},
  "ray": {"pointer": {"start": "picker", "button": "left", "holdMs": 2000}}
}
```

Use a single portable Qt key sequence per entry. The actions
`:compact` and `:expand` control panel size. A JSON null removes a
session default. The session publishes changes over its local control
socket. A window sends a chord and the session runs its current command.
The observation socket stays read-only.

## Inspecting a possible destination

The current observer, the item being inspected and a possible destination
can all differ. Picking a point on Standpoint changes the candidate. Esc
dismisses it. **Jump here** commits travel. The observer marker follows
reports from Ray. Keep it independent of the selection and treat missing
telemetry during loading as pending. The [recorded Standpoint journey](https://github.com/splativerse/splativerse/tree/main/programs#drive-and-record-navigator)
checks this interaction through actual pointer and key input.

## Spatial shortcuts

The bottom strip shows the loaded system in orbit order, with moons next
to their planets. Its spheres stay visible even when several orbits
shrink to a single point. Click a sphere to select it. The shaded tile
marks the selection and the underline marks the camera focus. Double-click
to centre the body and fit its rings and immediate satellites. Use **Back**
to return to the previous scope. If the strip fills up, use the arrows or
roll the wheel over it to reach the other bodies without zooming.

On a Spatial signpost, click the arrow or its rotated label to select.
Double-click to open the parent or neighboring system. Right-click offers
the same destination. Back restores the departure camera and selected sign.
These actions browse the diagram. Ray keeps its view until explicit travel.

Fine lines extend the stellar signposts toward their hosts. In **true
scale**, zoom out until you see the stars at the other ends of the lines.
The arrow and label move onto the line and stay readable while the visible
segment has room for both. Zoom back in to recover a hidden label.
**From · Home** marks the system you browsed before opening a neighbor.
Go on to another star and the label changes to the previous host's name.
The distance is the separation between systems. The line is a bearing
for browsing and says nothing about Ray's position or a flight path.

Double-click **From** to restore the last view in that system, including
its selection, angle and zoom. This can skip several local views, for
example after inspecting a belt. **Forward** still visits each skipped
view in order. **Back** always moves one view at a time. The return marker
remains available outside the chosen radius and does not increase the
in-radius count. If the catalog supplies no common position, use Back.

The parent arrow appears around a group of moons. Peer arrows use the
same catalog identifiers and system-opening action as Nearby stars.
A direction without an address, such as the galactic center in the local
sample, has no travel action. Up remains available on the scope bar.

With Follow Ray enabled, the observer remains attached to the live
scene when browsing another system. The session marks its pose with
`outsideScope` and keeps `shown` empty for the system being browsed.
A local namesake must never display the departure marker. Back reconnects
the marker if the same scene is still running and source, statements,
catalogue and frame agree. Returning does not replay the opening camera.
This association lasts for the session. It is separate from saved resume.

## Run a diagnostic and open its reports

Right-click the session history and choose **List diagnostics**. Each
registered tool shows its arguments and purpose. **Insert** puts its name
in an empty prompt. Supply the arguments and press Enter to run it.

For a [report from the map](README.md#choose-an-observation), choose
**Inspect site** and run `tool site-report`. This exports the point or
footprint as it was when you inspected it. Moving the crosshair or
reading an atmospheric column leaves the export unchanged. Choose
**Inspect site** again to update it.

For a shoreline study, first move Ray to a coast. Insert `tool wind-fetch`
and add `9 65 4.5` to compare winds of 9 and 4.5 m/s blowing toward 65°
at the same site. The tool samples the ground below Ray’s camera. Selecting
a point on the System map leaves that camera in place. **Sample 100 m
radius** inspects the selected footprint separately. Wind fetch still
requires an observer at the site.

Choose **Open report 1 in browser** or **Open report 2 in browser** below
the result. The reports follow the order of the wind speeds. Expand the
summary to see the file paths. Navigator only opens local HTML files
under `SPLATIVERSE_OUTPUT/reports/<run>/` when you click their links.


## Working in three dimensions

Wheel zoom keeps the focused entity centred, even when the pointer rests
over a different object. In true scale, roll out from a planet to the
stellar neighbourhood and back. Ctrl+wheel moves one decade per notch.
In the orbit view, click **Locked on** to zoom at the pointer, or pan
with Ctrl+drag or Shift+drag. Choose **Refocus** to centre the original
entity at the current magnification. Opening another entity locks to it.

At stellar distances, **Radius** limits which sampled stars are drawn and
pickable. Auto follows half the width of the view. Choose a fixed radius
in parsecs to hold that distance as you zoom. Distance is measured in
three dimensions around the camera target, so a star directly behind
another may still be outside the radius. The count describes visible
members of a bounded sample. Zooming does not search for planets. The
grid fades while browsing and becomes clearer when you mark or lift it.

A click on the visible grid intersects the viewing ray with the plane in both
ortho and perspective. A drag, a hit on an object or a click beyond the grid
doesn't place a point. A dashed line joins a lifted marker to its original
height. Esc clears a marker after a pinned selection has been dismissed.

The reference is the Spatial focus, independent of selection and camera pan.
At neighbourhood scale the current system defines zero. The view uses the
position supplied by the provider for its root. A multiple-star provider
should place that root at the barycentre. True scale reports physical lengths.
Even scale reports offsets in current grid cells since orbital distances are
compressed. Changing the focus or distance scale starts a fresh plane.
Back restores the plane with the camera.

Shift+wheel advances by a fifth of a cell at most, capped at nine display
pixels at the camera target. A stop within 55% of a step attracts the plane.
The nearest visible centre wins. The input keeps accumulating independently,
so fine scrolling can leave a stop. Alignment gives a ring and a name.
One bright pixel marks the foot of each height line, including a line of
zero length. It tracks the plane continuously between grid lines.
Moving this plane never selects an object, opens a card or moves Ray.

![A point marked on the left of the orbital grid as it aligns with p1](figures/orbit-plane.png)

The radial grid in an atlas snapshot uses the same marker, pan and soft
stops. Its centre is the focus frame's origin. A child's offset is measured
in that frame. The atlas lays the disc along its first two axes. Spatial
displays those offsets as X, Y, Z equal to the first, third and negative
second components, respectively. A child without a measured position
stays in the list and supplies no stop. The torus tracer has a separate
surface gesture.

![A measured galaxy frame aligned with an arm 2.114 thousand light years above the origin](figures/atlas-plane.png)

## Selection card

A click pins a short description beside the chosen object. Its heading
gives the identifier and parent. The first row works in Navigator. The
second row controls the observer in Ray. Esc dismisses the card.

![Spatial card with a shared p12 portrait and a separate Travel in Ray menu](figures/live-selected.png)

| Goal | In System | In Spatial |
| --- | --- | --- |
| Explore the current view | Open a child diagram | Zoom to the object and its surroundings |
| Compare views | Spatial view centres the object | System view opens its diagram |
| Explain the data | Inspect | Inspect |
| Move the observer | Travel in Ray | Travel in Ray |

**Inspect** opens a temporary list of properties for the chosen body.
Click a row to see how the value was computed. Close the list with
**Close**, Esc or a click outside. It leaves the saved layout alone.

**Travel in Ray** lists the places the provider offers and labels
substitute terrain. Opening the menu leaves the observer where it is.
On a map pick the second row offers the applicable actions at the chosen
coordinates. Right-click uses the same body actions.

![Switch from the System diagram back to the selected object's Spatial view](figures/live-sys-card.png)

The session already prepares missing portraits in the background with
`plate --fill`. Both cards borrow the same completed file as the System
diagram. They can appear before the portrait is ready. No card invokes
`picture`, which remains a console command for a separate large illustration.

### Fit the selection

In Spatial, double-click or use **Zoom to** to frame a body, rings and
immediate orbit paths. A leaf fills the available frame. Opening a
different focus makes one visit in history. Use **Back** to recover
the earlier camera. A measured atlas frame expands to include the known
extents of its immediate children.

![A moon framed by double-click](figures/moon-extents.png)

## Browse a sampled galaxy

Run `./splat 190 --profile atlas` and enter `graph browse spiral`. Select
an arm in System, then turn the same sample in Spatial. Double-click an
arm to enter its region. Use Back to return. Try `graph browse veil` for a
diffuse distribution.

![A barred spiral from the System diagram](figures/spiral-system.png)

![Spatial view of the same sample with one arm selected](figures/spiral-spatial-selected.png)

![A sample from a diffuse galaxy](figures/veil-system.png)

[Bodies supplies the sample](https://github.com/splativerse/bodies/blob/main/atlas/README.md#sampling-a-galaxy).
A tagged point leads to its existing component. The remaining points
show density only. Neither view creates stars or moves Ray.
