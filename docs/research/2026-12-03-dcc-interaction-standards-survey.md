# Survey: interaction behaviour standards in 3D DCC and CAD apps

Date: 2026-12-03. Apps: Blender, Maya, Unreal Engine editor, Fusion (360), Onshape.
Audience: forgedcc Track D (path.ux), and anyone deciding which interaction contracts the forgedcc shell must provide.

## 0. Method and confidence
- Each claim is tagged by evidence:
  - **[V]** seen in vendor documentation during this session's searches (links in section 9).
  - **[K]** from the author's prior knowledge, not re-checked. Treat as a lead, not a fact.
  - **[?]** uncertain or version-dependent; check before relying on it.
- Search coverage was uneven. Blender brush assets, Fusion selection/timeline/marking menu, Onshape rollback bar, UE mode shortcuts and Maya hotkeys were checked. Most of the rest is [K].
- "Standard" here means a behavioural contract that holds across object types and editors inside one app, so a user can predict it. Looks and layout are out of scope.

## 1. Summary table

| Axis | Blender | Maya | Unreal editor | Fusion | Onshape |
|---|---|---|---|---|---|
| Unit of "what is selected" | Datablock-level object, plus per-editor element selection (mesh elements, bones, keyframes, nodes, outliner rows) | DAG/DG nodes, plus component masks | Actors, then components; sub-element selection only inside Modeling mode tools | Bodies, faces, edges, sketch entities, components, timeline items | Parts, faces, edges, sketch entities, features in the list |
| Modes | Explicit, global per object (Object/Edit/Sculpt/Paint/Pose...) | Implicit: menu sets plus selection-mask and tool context | Explicit editor modes (Select, Landscape, Foliage, Mesh Paint, Modeling, Fracture) | Workspaces (Design, Render, Simulation, Manufacture, Drawing); sketch is an in-context environment | Part Studio / Assembly / Drawing tabs; sketch is a feature-edit state |
| Tool slots | Per workspace and mode active tool; brush assets per paint mode | One active tool context; per-tool Tool Settings | Per mode toolbox, tool lifecycle with accept/cancel | One active command; dialogs are modal | One active feature dialog |
| Last-operation recall | Adjust Last Operation panel, Repeat Last, Repeat History | Repeat last (G), Script Editor echo, Recent Commands | Undo History; no redo-with-parameters | Timeline: edit any past feature | Feature list: edit any past feature |
| Radial menus | Pie menus, user-editable keymap | Marking menus and hotbox, user-editable | None standard [K] | Marking menu (right-click) | Context toolbar/menu [?] |
| Viewport display | Overlays and shading popovers, three engines | Show/Shading/Lighting menus, renderer dropdown | View modes, show flags | Visual style, display settings | Display states, view cube |
| Window manager | Split/join areas, no free docking; workspaces | Docked panels, layouts, workspaces | Slate tab docking, floating, layouts | Fixed panes plus workspaces | Browser tabs, fixed panes |
| History | Linear undo stack + Undo History | Undo queue + construction history | Transaction undo + Undo History | Parametric timeline | Parametric feature list, versions, branches |

## 2. Selection
### 2.1 Blender
- One verb set for every editor: click, Shift-click extend, box, circle, lasso, All/None/Invert, Select Linked, Select Similar. [K]
  - Most of these operate the same on mesh elements, bones, curve points, nodes, keyframes and outliner rows. This is the most-cited consistency win.
- Active vs selected is a first-class distinction: many operators act on the selection, some on the active item only (Properties editor, active modifier). [K]
- Selection mode in Edit Mesh is a sub-mode of the mode (vertex/edge/face, keys 1/2/3 by default). [K]
- Selectability is a per-object flag and a per-collection/view-layer flag, independent of visibility. [K]
- Left-click select is the default since 2.80. [K]

### 2.2 Maya
- Selection masks are the filter: hotkeys or the Q marking menu toggle object, component and type masks. [V] Q opens the Selection Mask marking menu.
- Components are reached by mask switching (vertex/edge/face/UV) rather than by a separate global mode; the mask state follows the selected object. [K]
- A "lead" selection (last picked) is shown in a distinct highlight. [K]
- Selection priority and quick-select sets exist as additional filters. [K]

### 2.3 Unreal editor
- Selection is of actors in the viewport and World Outliner; components are selected within an actor, and the Details panel shows whichever is selected. [K]
- Element-level selection is not general. It exists inside Modeling mode tools (their own vertex/edge/face selection) and inside asset editors (Material, Blueprint, Sequencer), each with its own selection rules. [K]
- Consequence: selection behaviour is less uniform across editors than Blender's, because each asset editor is a separate window with its own rules. [K]

### 2.4 Fusion
- A Selection Priority filter limits picking to one type (bodies, faces, edges, components); only one is active; clicking the active one clears it. [V]
- Selection is "sticky" to the active command: command dialogs ask for specific selection inputs, each with its own filter. [K]
- Box selection direction chooses window versus crossing semantics. [?]
- Selection filter state is shared across workspaces, which users report as a nuisance (Design's filter overrides Manufacture's). [V, forum thread]

### 2.5 Onshape
- Selection inside a feature dialog is always bound to a named input field: click a field, then pick geometry, then it fills that field. [K]
- The feature list and parts list select features and parts as rows, with the graphics area highlighting them (same as the Blender outliner idea). [K]
- Filters appear contextually in sketches, assemblies and drawings. [?]

### 2.6 Takeaways
- A shared **selection-set abstraction** (set, active, lead) with the same verbs across editors is the Blender standard. Maya and CAD apps instead filter by type.
- CAD apps bind selection to a command input slot; DCCs bind it to an implicit "current selection". forgedcc needs both: the input-slot form is how a tool declares what it needs.

## 3. Modes and tool slots
### 3.1 Blender
- Modes are per-object and global to the viewport: Object, Edit, Sculpt, Vertex/Weight/Texture Paint, Pose, Particle Edit, Grease Pencil modes. [K]
- The active toolbar tool is stored **per workspace and per mode**, so switching mode restores that mode's last tool. [K]
- Tools carry their own keymap and their own gizmo, e.g. Edit Mesh gizmo tools (Move/Rotate/Scale/Transform), Extrude, Bevel, Loop Cut, Measure. [K]
- Brush assets, since 4.3: brushes are assets in libraries; the active brush is still referenced from the mode's tool settings, and the asset shelf lists brushes valid for the current mode. [V] The old per-brush toolbar slots (one toolbar entry per brush type) were reorganised, with community reports of groups of brush tools no longer reachable. [V, forum reports; not an official changelog]
- The asset shelf size and display settings are stored per mode. [V]
- Contract to note: **mode owns tool state; tool state survives mode switch.**

### 3.2 Maya
- "Modes" are weaker: menu sets (Modeling, Rigging, Animation, FX, Rendering) swap the menu bar and shelves, not the tool state. [K]
- Tool contexts (Move, Rotate, Scale, Select, Sculpt Geometry, Artisan paint tools) are one active tool at a time; each has a Tool Settings window opened by double-clicking the tool. [K]
- `Y` re-selects the last non-transform tool, `G` repeats the last action. [V]
- Component-mask state plays the role Blender gives Edit Mode.

### 3.3 Unreal editor
- Editor Modes are explicit and have shortcuts: Shift+1 Select, Shift+2 Landscape, Shift+3 Foliage, Shift+5 Modeling. [V]
- Landscape mode has three sub-modes (Manage, Sculpt, Paint) shown as icons at the top of the mode panel. [V]
- UE5 modes are built on the Interactive Tools Framework: a tool starts, shows properties, and ends with Accept or Cancel. [K]
- Mode panels open to the left of the viewport. [V]

### 3.4 Fusion
- Workspaces select the command set and data type (Design, Render, Animation, Simulation, Manufacture, Drawing). Ctrl+[ and Ctrl+] cycle them. [V]
- Inside Design, toolbar tabs (Solid, Surface, Mesh, Sheet Metal, Plastic) group commands; they do not change data model. [K]
- Sketch is an environment with an explicit Finish Sketch. [K]
- Parametric vs direct modelling is a document-level toggle of whether design history is captured. [K]

### 3.5 Onshape
- Documents hold tabs (Part Studio, Assembly, Drawing, imported files); each tab has its own toolbar. [K]
- Editing is always "a feature in a dialog": New or Edit puts the app in a state with accept (check) and cancel (x). [K]

### 3.6 Takeaways
- Three patterns: **global mode** (Blender, UE), **mask/context** (Maya), **document type** (Fusion, Onshape).
- Only Blender and UE give each mode its own remembered tool and tool-settings object. If path.ux wants Blender-like behaviour, modes need a first-class "tool state record".
- UE's Accept/Cancel tool lifecycle matches CAD dialogs and could unify them with Blender's modal operators.

## 4. Operators, redo and the "last command" idea
- **Blender** [K]:
  - Every action is an operator with typed properties, with the REGISTER and UNDO flags deciding if it appears in the **Adjust Last Operation** panel. The panel re-runs the operator from the pre-state when a property changes. This is the central standard here.
  - Related: Repeat Last, Repeat History, and the Undo History menu.
  - Tooltips show the Python path, and the Info editor logs executed operators as Python. Scripting parity is by construction.
- **Maya** [K/V]:
  - Script Editor echoes MEL/Python for most actions; `G` repeats the last one [V]; the hotbox shows recent commands [V].
  - Tool Settings window holds persistent per-tool settings; the Channel Box and Attribute Editor edit node attributes live.
  - Because the dependency graph keeps construction history, re-editing earlier operations is via nodes, not via a last-op panel.
- **Unreal** [K]: edits are transactions with Undo History; there is no re-run-with-parameters panel. Modeling mode tools show parameters while active, then bake on Accept.
- **Fusion** [V/K]:
  - The Timeline records each feature and captures parametric history [V].
  - Editing a feature in the past is double-click, change, and the rest recomputes. The Browser organises bodies, components, sketches and construction items [V].
  - This is a generalised "adjust last operation" over the whole history, with failure markers when later features break.
- **Onshape** [V/K]:
  - The feature list has a rollback bar: features below it are suppressed; drag it, or use Roll to here and Roll to end; arrow keys move it one step when selected [V].
  - The rollback position is shared with collaborators in some ways (view-only users lose live updates when they move it) and blocks release [V].
  - Document history, versions and branches sit above that (Git-like). [K]

### Takeaways
- Two families: **operator replay** (Blender: only the last op is live) and **parametric history** (Fusion, Onshape: all ops are live; Maya in a node-graph form).
- A host that wants both needs commands that carry typed, serialisable parameters and a re-runnable pre-state. coredcc's command/Status model is the natural base [K, not checked against coredcc here].

## 5. Menus, radial menus, shortcuts, search
- **Blender** [K]:
  - Pie menus are bound to keys (Tab for mode, Z for shading, `.` for pivot, etc.) with direction and number-key selection; menus show underlined letter accelerators; F3 searches menus; popup menus accept number keys. Verify the exact number-key rules against the manual.
  - Keymaps are data: each tool and editor has a keymap, editable in Preferences, with one presets layer.
- **Maya** [V/K]:
  - Hold-and-drag marking menus on RMB, Space for hotbox; a Marking Menu Editor lets users bind any menu to any hotkey and add it to the hotbox [V]. Hotkey Editor with named commands. [K]
- **Unreal** [K]: right-click context menus and toolbar dropdowns; viewport shortcuts and Chords in Editor Preferences; no radial menus as standard.
- **Fusion** [V/K]:
  - Right-click shows a marking menu: frequent commands on the wheel, rest in an overflow menu [V].
  - `S` opens a searchable command shortcut popup [K]; Ctrl+[ / Ctrl+] cycle workspaces [V].
- **Onshape** [K/?]: Search tools (Alt+C) searches commands; shortcuts shown with `?`; right-click context toolbar in the graphics area. The radial-menu claim in the user's brief was not verified for Onshape.

### Takeaways
- Four common ingredients: **command search**, **radial menu bound to key hold**, **per-command shortcuts that are user-editable data**, **context menus by selection type**.
- Blender and Maya treat menus as data (keymap, Marking Menu Editor); Unreal and Onshape less so.

## 6. Viewport overlays and display
- **Blender** [K]: three kinds of toggles with distinct homes:
  - *Shading* (Wireframe/Solid/Material/Rendered) with the engine chosen in Render properties (EEVEE, Cycles, Workbench).
  - *Overlays* popover: gizmo-like helpers drawn on top of any shading (grid, wireframe, normals, statistics, mode-specific overlays).
  - *Gizmos* popover for navigation and tool widgets; per-mode overlay sections.
- **Maya** [K]: Show / Shading / Lighting menus; the Renderer menu switches between Viewport 2.0 and others; Arnold has its own Render View.
- **Unreal** [K]: View modes (Lit, Unlit, Wireframe, buffer visualisation), the Show menu of per-class flags, Game View (G) to hide editor helpers, per-viewport realtime and camera speed.
- **Fusion** [K]: Display Settings in the navigation bar (visual style, environment, effects, ViewCube); object-visibility toggles in the Browser.
- **Onshape** [K]: view cube, display states (assemblies), per-part appearance; the render studio is separate.

### Takeaways
- The Blender split of *shading* vs *overlay* vs *gizmo* is the most explicit. UE's per-class show flags are the most systematic filter by object type.
- Hidden vs unselectable vs render-disabled are separate flags in Blender, and also in Maya's layers; CAD apps conflate them more.

## 7. Window management
- **Blender** [K]: tiling areas that split and join by dragging corners; workspaces swap whole layouts; floating windows are temporary; no free docking. Any area can hold any editor, so editors are interchangeable.
- **Maya** [K]: dockable panels and panel layouts, Workspaces, plus separate editors in windows.
- **Unreal** [K]: Slate tabs dock anywhere and float; each asset opens in its own tabbed window; layouts can be saved.
- **Fusion** [K/V]: fixed Browser, Timeline, canvas and toolbar; workspaces change the toolbar. [V]
- **Onshape** [K]: browser tabs per tab type; fixed side lists.

### Takeaways
- Interchangeable editors (Blender) make the "every editor shares selection and keymap behaviour" promise possible. CAD apps avoid the problem by having few editors.

## 8. Implications for forgedcc (proposals, not decisions)
- Treat these as contracts path.ux should offer, in rough priority:
  1. **Selection sets** with set/active/lead, one verb set, and per-editor adapters. (Blender)
  2. **Mode records** that own tool state and tool settings, restored on switch. (Blender, UE)
  3. **Command parameters as data**, re-runnable, backing both Adjust Last Operation and parametric redo. (Blender, Fusion, Onshape)
  4. **Accept/Cancel tool lifecycle** for interactive tools. (UE, CAD)
  5. **Menus and radial menus as data**, with command search and per-command shortcuts. (Blender, Maya)
  6. **Shading / overlay / gizmo** as three separate display toggles, with per-class show flags. (Blender, UE)
  7. **Scripting parity**: every UI action is a command a script can issue and an Info log can echo. (Blender, Maya)
- Open questions for the owner:
  - Is the target closer to Blender (operator replay) or Fusion (parametric history)? That decision shapes section 4.
  - Does the shell need free docking (Unreal) or is Blender's tiling enough?
  - Which of these belong in coredcc (command model) rather than path.ux? Per CLAUDE.md that is a request to `forge-planner`.

## 9. Sources
- Blender brush assets: https://code.blender.org/2024/07/brush-assets-is-out/ ; manual "Manage Brushes": https://docs.blender.org/manual/en/4.3/sculpt_paint/brush/brush_management.html ; community feedback: https://devtalk.blender.org/t/brush-assets-feedback/35498
- Fusion selection and priority filters: https://help.autodesk.com/cloudhelp/ENU/Fusion-Model/files/SLD-SELECTION.htm ; https://help.autodesk.com/cloudhelp/ENU/Fusion-Model/files/SLD-SELECTION-PRIORITY-FILTERS.htm
- Fusion timeline: https://help.autodesk.com/cloudhelp/ENU/Fusion-Assemble/files/ASM-TIMELINE.htm ; interface: https://help.autodesk.com/cloudhelp/ENU/Fusion-GetStarted/files/GS-THE-FUSION-INTERFACE.htm ; marking menu: https://www.autodesk.com/products/fusion-360/blog/quick-tip-marking-menu/ ; Edit in Place: https://help.autodesk.com/cloudhelp/ENU/Fusion-Assemble/files/ASM-EDIT-IN-PLACE-SUPPORTED-COMMANDS.htm
- Onshape feature list and rollback: https://cad.onshape.com/help/Content/feature_list.htm ; https://www.onshape.com/en/resource-center/tech-tips/tech-tip-roll-to-here-roll-to-end
- Unreal editor modes: https://dev.epicgames.com/documentation/en-us/unreal-engine/level-editor-modes-in-unreal-engine
- Maya hotkeys: https://help.autodesk.com/cloudhelp/2025/ENU/Maya-KeyboardShortcuts/files/GUID-30CACC9D-8FBE-4B85-8A8F-C5ADF32DDD4E.htm ; Marking Menu Editor: https://help.autodesk.com/cloudhelp/2015/ENU/MayaLT/files/Basics_Windows_and_Editors_Marking_Menu_Editor.htm
