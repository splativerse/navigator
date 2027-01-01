# Search nearby systems

In **System** or **Spatial**, choose **Explore → Find nearby**. This
option appears when the current system has a stellar catalogue.
The label **Near** identifies the centre of the search.

1. Set the radius in parsecs and the number of host stars per page.
2. Choose **Stars** for a quick catalogue lookup. To check systems for
   **Planets**, **Moons** or **Belts**, start with a small host budget.
   You can also restrict the search to a stellar class.
3. Choose **Search**. The bar reports how many hosts have been checked
   so far and whether the catalogue covers the entire search volume.
   Use **Next page** to check more hosts or **Cancel** to stop a search.
4. Select a result row to inspect the system and its matching object
   while Ray stays in place. The next search starts from this system.
   **Close** hides the controls and keeps the results in the session history.

## Commands

Use `find near PC HOSTS [conditions]` in the terminal or Navigator. The
first number is a physical radius in parsecs. The second limits the
number of stars to examine on this page. The centre is the system you
are browsing. Searching and opening a result leave Ray's camera alone.

| Activity | Command |
| --- | --- |
| List the nearest 16 stars within 5 pc | `find near 5 16` |
| List up to 32 stars of class G within 25 pc | `find near 25 32 star.class=G` |
| Check two nearby class M systems for belts | `find near 5 2 star.class=M kind=belt` |
| Look for planets with a pressure above one bar | `find near 5 16 kind=planet pressure>1` |
| Continue the last nearby search | `find near more` |

Try the belt search in the kept system 190. Choose the `s16-1` row for
`b2`, or enter `near s16-1 b2`. This opens the system with its own host
star's assigned properties. Use `near home` to return. Travel requires
an explicit command. A belt identifies a population and its extent.
The dots in its diagram have no individual addresses.

## Inspect a match

From home in system 190, try `find near 30.66 16 kind=planet sea>0 sea<1`
to look for partial seas within about 100 light-years. Pick a row, or
enter `near s20-3 p14`. The selected body has priority when drawing
missing thumbnails for the new system. Use `why p14.map` for the map
source and `picture p14` for a larger portrait. A new system selection
cancels the old thumbnail batch. The scan itself requests no portraits.

## Coverage and cost

The provider supplies a finite catalogue. It covers all generated stars
within 5 pc of the original home system and brighter stars farther out.
The search excludes home and the current host. It uses the full
catalogue even when Spatial shows a smaller sample. When part of the
search sphere lies beyond the complete region, results say
**Magnitude-limited catalogue**. An empty result there leaves open the
possibility of fainter stars.

Set a positive radius up to 500 pc and a budget of 1 to 128 hosts.
Distance and exact stellar class filter the catalogue first. A list of
stars needs no planetary generation. Conditions on planets, moons or
belts use the system provider for each remaining host in the page.
Conditions use the same units and vocabulary as `find`. A single kind
name such as `lakes` also works. An unsupported property such as
`star.binary` produces an error even in an empty radius.

Pages follow distance order, breaking ties by host ID. Each page
reports its own match count and lists up to 200 rows. Reduce the host
budget if a page overflows. Zooming or lifting the grid leaves the
query unchanged. After changing systems, return to the original centre
to continue or start a new search. Cancel with Ctrl+C at the prompt.
A cancelled continuation can be retried without skipping hosts. The
session remembers one continuation until it exits.

## Automation

Read `entry.details.search` on a completed command. It records the
catalogue seed and content revision, centre, radius, predicate,
eligible host count, page offset and budget, hosts examined, systems
generated, matches and truncation. `more` means more candidates remain.
`completeVolume` describes catalogue coverage independently of paging.
The revision identifies the neighbourhood provider output. Record
the system generator revision separately for reproducible studies.
Each row's action in `details.clicks` carries a catalogue revision guard.
Use it to inspect a result without losing the stellar properties that
determined the match.
