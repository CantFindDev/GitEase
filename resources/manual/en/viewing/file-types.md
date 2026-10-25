# What each kind of file shows

| Kind of file | What you see |
|---|---|
| Text and code | The lines that changed, side by side or one under the other, with the changed words marked |
| Markdown | The page as it reads, or its source — a switch in the header |
| Pictures | Before and after with a slider, laid over each other, or side by side; zoom and move both together |
| Photoshop (.psd, .psb) | The picture, with every comparison above |
| Video | Before and now side by side, playing together with one set of controls |
| 3D models (fbx, obj, gltf, glb…) | Before and now in one camera: drag to turn, scroll to zoom; Material / No material, Light, Wireframe; what changed in size and triangles. A model with animations plays them on both sides together: pick one, pause (Space) or drag through it, or choose Rest pose. A model with a skeleton has **Bones**, which draws its bones over it |
| Unity materials | On two balls, before and now, coloured the way their shader (Shader Graph or .shader) colours them, with their maps: metallic or specular, smoothness, normal and detail maps, occlusion, height, emission and clear coat. A model in a Unity project wears the project's materials too |
| Unity Shader Graphs (shadergraph, shadersubgraph) | **As a graph**, the way Unity draws it, without opening Unity: nodes, wires, groups, sticky notes and the Vertex and Fragment stacks. **Before**, **Now** or **Changes**: new nodes and wires are green, removed ones red and dashed, changed ones yellow, moved ones blue with an outline where they were, each with a word on it. The list under the graph says what changed (for example "Fresnel Effect: Power was 5, now 3"); click a line to go to that node. Drag to move around, scroll or pinch to zoom, double-click to see all of it. **Text** shows the file's changed lines instead. Graphs saved by Unity before 2020.2 are drawn too, with their master node as a node in place of the stacks |
| FMOD Studio projects | One row, **FMOD project changes**, listing each event, bus, bank and sound that changed, in Studio's own words; with FMOD Studio on your computer you can hear each event before and now. See [FMOD Studio projects](topic:viewing/fmod) |
| Unreal assets | Their thumbnail and kind |
| MIDI | Played on a piano |
| Anything else | Its size and kind instead of unreadable data |

Files in old snapshots open the same way.
