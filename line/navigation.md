# Navigator interaction brief

A person looking at a system should be able to inspect a planet, compare its position with its neighbours, open its map and get back to the same view without moving Ray.

## Reading the window

| Question | Where to look | Example |
| --- | --- | --- |
| Which frame am I exploring? | The last breadcrumb and the solid square on the scale | Local / star |
| What have I picked? | The card, the inspector labelled Selected and the hollow circle on the scale when a width is known | p12 |
| What can I do here? | Open the selection, or right-click the object or map point | Open p12, Travel here |
| How do I retrace my steps? | Back and Forward follow visits. Up and breadcrumbs follow parents. | After jumping from cluster to world, Back returns to cluster. Up from cluster goes to arc. |

The default click selects. A double-click or **Open** changes the focus. The explicit Open action lets people enter a small target without having to double-click it. A prompt that asks for a body still takes a single click as an answer. This follows [desktop mouse conventions](https://learn.microsoft.com/en-us/windows/win32/uxguide/inter-mouse).

System and Spatial share the subject and selection. Spatial keeps its own orientation and zoom when you switch tabs. This draws on the [linked views in ArcGIS](https://pro.arcgis.com/en/pro-app/3.4/help/mapping/navigation/introduction-to-linked-views.htm) and [Blender's Frame Selected](https://docs.blender.org/manual/en/latest/troubleshooting/3d_view.html). The diagram can summarise a whole system while a close view in Spatial helps you judge the position of a moon.

A name and the power beneath it open the same object. Dim marks indicate unavailable frames. Compare temporarily turns the ruler into a width picker. Done returns to the frame. In the atlas, a measured child becomes available as soon as you select it.

[Navigation history](https://learn.microsoft.com/windows/apps/develop/ui/navigation/navigation-history-and-backwards-navigation) records successful changes of frame. [Breadcrumbs](https://learn.microsoft.com/windows/apps/develop/ui/controls/breadcrumbbar) show ancestry. A window keeps up to 64 visits, including the Spatial camera when available. Selecting, rotating, continuous zoom and comparing widths do not add visits. Replacing the system or its body data clears the history.

## What to try

1. In System, select p12. Look for **Selected p12** alongside **Local / star**. Switch to Spatial and check the same planet is marked.
2. Turn the view. Open p12 from the ruler. Check the planet map in System. Go Back and check the previous angle in Spatial.
3. In the example atlas, select cluster. Open it from the exponent, then click world. Compare Back with Up.
4. On a body map, right-click a point. Travel here targets that point. Saved places belong to the body. Browsing alone leaves the Ray observer in place.

The generated local system and the authored example atlas have separate origins. The Atlas button queries the example origin. It does not infer the position of Ray.
