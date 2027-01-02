# 1. Driven values and time

This part covers values that something computes: what such a value is, who may compute it, how a reader gets
it, what happens when a person edits it, and how time is counted. The strategy calls driving any property by
datapath "the real design work" (§6). Today only an object's channels can be driven.

Part of [the animation and rigging design](README.md). Nothing here is built.

## Terms
- **Stored value:** the value that the block holds. A save writes it, and undo records it.
- **Driven value:** a value that a source computes for a member, at a time.
- **Held value:** a value that a person gave an animated target at the current time and hasn't keyed yet
  ("Editing a driven value", below).
- **Evaluated value:** the held value where a target is held, the driven value where a member has one, and the
  stored value elsewhere.
- **Source:** the code that computes driven values. There are three sources: animation curves, rigs, and the
  driver graphs that exist today.
- **Target:** one member of one block, or one component of a vector member.

coredcc already uses "driven" for object channels (`kDrivenAspect`, `OverrideProvider::Driven`). This design
uses the same word for every member.

## Driven values are kept beside stored values
- **A driven value never replaces a stored one.** `scene/overrides.h` states this rule for channels: "A driven
  channel's stored value stays what it is: the commands don't write it." This design applies the rule to
  every member.
  - One command is an exception today and stays one: `setTransformType` "bakes the driven values into the new
    type" (`scene-evaluation.md`).
- The alternative is to write each frame's values into the blocks, as Blender does. This design turns the
  alternative down for three reasons:
  - A save would write the values of whichever frame the document was at. forgedcc's saves reuse the blocks
    that didn't change, and after a scrub every animated block would count as changed.
  - `BlockSnapshot` undoes by a block's bytes, so the position of the playhead would get into undo steps.
  - Worker threads can't write blocks, because coredcc's public API is for the main thread only. Cached
    playback needs values for times other than the current one, computed on worker threads.

## Three kinds of target

| Kind | Example | Where the driven value is kept | Who reads it |
|---|---|---|---|
| A channel of an object's transform | `objects["cam"].location[0]` | `ChannelOverrides`, through `OverrideProvider` (exists) | `evaluateScene`, `computeState`, the commands |
| A channel of a rig's control | `objects["hero"].pose.controls["hand_L"].rotationEuler[1]` | the rig instance's input buffer ([part 3](03-rigs.md)) | the rig's program |
| Any other member | `lights["key"].illuminance`, `materials["skin"].custom["wet"].value` | the `DrivenValues` table (new) | the code that reads the member |

- **Most channels of a production scene are control channels.** A character has thousands of them. Their
  values go from the curves to the rig in flat buffers and never pass through the Library during a frame.
- **Other driven members number tens to hundreds in a scene.** Their path can be general and cost a little
  more for each value.
- An action addresses all three kinds by datapath ([part 2](02-curves-and-actions.md)). The kind of each path
  is found once, when the action is bound.

## The `DrivenValues` table
The `DrivenValues` table is the new piece. Each Library has one. It is used on the main thread only, and it
belongs in `api/` because it deals with members.

```cpp
/** One driven member of a block. */
struct DrivenMember {
  StableRef target;        // the whole member: its owner and keys
  uint32_t components;     // bit i: component i is driven
  double values[16];       // a Bool, an Int or an Enum as a double
};

class DrivenValues {
public:
  static DrivenValues &of(Library &lib);

  /* For readers. `any` is false for nearly every block, and costs one probe. */
  bool any(const BlockId &block) const;
  std::span<const DrivenMember> of(const BlockId &block) const;
  uint64_t version(const BlockId &block) const;

  /* For sources. A target is registered once, when something is bound to it. */
  Result<TargetIndex> addTarget(Context &ctx, const StableRef &target, int source);
  void set(TargetIndex target, uint32_t components, std::span<const double> values);
  /** Posts one notification for each member whose evaluated value moved since the last call. */
  void publish(ChangeBus &bus);

  /* For a module that keeps evaluated values in buffers of its own. */
  void addAccess(StructTypeId owner, EvaluatedAccess access);
};

/** The evaluated value at a path. */
Result<PropValue> getEvaluated(Context &ctx, const ResolvedPath &rp);
/** An edit of the evaluated value: a stored write, a hold, or a refusal that names the source. */
Status setEvaluated(Context &ctx, const ResolvedPath &rp, const PropValue &value);
```

The sketch shows the shape of the API, not its final signatures.

- **A target's path is resolved when the target is registered.** No frame resolves a path.
  - A `ResolvedPath` can't be kept between frames. It "holds raw pointers into live data" (`api/resolve.h`),
    and nothing checks whether a kept one is still valid.
  - A `ResolvedPath` has a durable address, its `canonical` member, which is a `StableRef`. `addTarget` keeps
    the `StableRef` and what it learned about the member: its kind, its number of components and its range.
  - Targets are resolved again when the Library's epoch moves, which it does when blocks are created,
    deleted, restored or detached. Watchers, `scene/` and `drive/` key what they keep on that epoch today.
- **A frame does no datapath work.** A source calls `set` with an index and numbers. Sources don't call
  `setValue`, because `setValue` copies the whole `PropertyDef` on each write, writes the stored value, and
  returns Busy while a graph evaluates.
- **`getEvaluated` and `setEvaluated` reach all three kinds of target.** The table answers for its own
  targets. `api/` can't see an object's provider or a rig's buffers, because `scene/` and the rig module are
  built on top of `api/`. So a module registers two functions for a type with `addAccess`: one reads the
  evaluated value of a member of that type, and one takes an edit of it.
  - `scene/` registers the two functions for an object's channels, and asks the `OverrideProvider`.
  - The rig module registers them for the controls of a pose, and reads the rig instance's inputs.
- **These kinds of value may be driven:** Bool, Int, Float, Enum, Vec2, Vec3, Vec4, Quat and Mat4. The table
  holds all of them as doubles. A double holds an Int exactly up to 2^53.
  - Strings, pointers, lists, structs and bytes are not driven.
  - A member inside a list or a struct value (a color ramp's stop, for example) is not driven in this design.
    `ResolvedPath::Kind::Inside` addresses such a member, so the table's key could grow by the steps inside
    the value.
- **The table holds the values of one scene at one time:** those of the last evaluation.
  - `getEvaluated` carries no time, and answers from the table.
  - `overridesOf` carries a time, and a source answers for that time or fails. The provider's contract says
    so: "If it can't (it only has another time's values, say), it fails" (`scene/overrides.h`).
    `SceneDrivers` evaluates its graphs first when it is asked outside an evaluation (`drive/drive.h`), and
    the table's sources follow the same rule.
  - A host that keeps two scenes at two times in one Library evaluates the scene that it shows before it
    reads values.
- **Sources have an order: curves, then rigs, then driver graphs.** When two sources drive one component, the
  later source wins. Channels follow that rule today: "the graphs win where both drive a channel"
  (`drive/drive.h`).

## Who may be driven: the `Animatable` flag
- `PropAccess::Animatable` exists (`props/kind.h`). It is written to files and shown in a member's meta, and
  no code acts on it.
- **This design gives the flag a meaning.** The code that owns a member sets the flag only when every reader
  of that member reads the evaluated value.
- `addTarget` refuses a member without the flag, and the channel gets a diagnostic. So a curve can't be bound
  to a member whose readers would ignore the curve.
- **`addTarget` reads the flag from the def that a kit registered in this process.** The flag also travels in
  files as def data (`props/def_data.h`), and a flag that came from a file says nothing about the readers in
  this process. A member of a placeholder is never a target.
- A custom property's `value` is an ordinary member, so it can carry the flag. Its readers are scripts and
  graphs, and both get an evaluated read (below).

## How a reader gets the evaluated value
There are three kinds of reader, and each needs its own way to the evaluated value:

1. **Datapath readers** (a property sheet, a script, a watcher).
   - `getValue` keeps its meaning and gives the stored value. `scene-evaluation.md` says the same about
     channels today: "Setting a path writes the stored value and doesn't see the driven one."
   - `getEvaluated` is new, and one call covers all three kinds of target (above).
   - A watcher gets an option to follow the evaluated value. `publish` posts to the ChangeBus, so a watcher
     with that option fires during playback.
   - In TS: `get(ctx, path, {evaluated: true})` and `set(ctx, path, value, {evaluated: true})`.
2. **Native readers of a block's data** (forgedcc's extractor reading a `render.Light`, for example). These
   readers use C++ structs and no datapaths, so `getEvaluated` doesn't reach them.
   - The kit that owns the type provides an evaluated read: a function that copies the values its readers
     need and puts the driven values over the copies.
   - For a member declared with `addField` (a plain field), coredcc can offer a helper. The helper applies
     `DrivenValues::of(block)` to a copy of the struct, through the member's own accessor. Whether the
     accessor allows this has to be confirmed in code.
   - A member with a computed setter is handled by its kit, or the member doesn't get the flag.
3. **Graphs.** A driver graph that reads a block sees stored values today. A node that reads the evaluated
   value is described under "Drivers for any property" (below).

## Notifications
- `publish` compares each target's new value with the value it published last. For each target that moved, it
  posts `ChangeBus::notify(owner, member, kDrivenAspect)`.
- **The notification carries `kDrivenAspect` and no other aspect.** `SceneDrivers` notifies driven objects the
  same way today (`drive/drive.h`).
  - A listener recognizes a driven change by `aspects == kDrivenAspect`.
  - Testing the bit alone tells a listener nothing. A write to an untagged member posts `kAllAspects`
    (`api/struct.h`), and `kAllAspects` contains the bit. No member of the data model is tagged today:
    `ApiMember::posts` exists (A7, stage W1), and the stage that would tag the members (W3) was put off.
- **A driven change leaves the stored data as it was,** so a host must not mark the document as changed
  because of one.
  - forgedcc saves with `saveLibrary(…, {repeated: true})`, which doesn't go by notifications. forgedcc's
    saves need no change.
  - A host that keeps a "modified" mark from the ChangeBus has to apply the test above.
- **The notification carries the member's name.** A listener that caches what it read from a block then
  reads only that member again. So an animated member costs its readers one member, and not the whole block.
- **The ChangeBus keeps at most 4,096 changed members between two flushes** (`kMaxPending`,
  `api/change_bus.h`). With more, "the next flush reads every watcher". The count is of distinct pairs of an
  owner and a member, from any poster.
  - A shot with 5,000 keyed channels passes the limit on every frame of playback. The host then reads every
    watcher that it has on every frame. That costs one read for each value that the host shows, however many
    channels there are.
  - The overflow moves a counter of the bus's own, which only watchers read. The Library's epoch doesn't
    move, so no path is resolved again.
  - Listeners are called at once and have no such limit.
- **A listener that asks for one aspect only doesn't get driven changes,** unless it also asks for
  `kDrivenAspect`. Each such listener has to be checked. A graph that reads a block asks for every aspect by
  default (`graph/exec_context.h`), so graphs do get them.
- Control channels post nothing during a frame. A rig's results are versioned and polled, as render geometry
  is ([part 4](04-deformation.md)). A watcher that follows a control channel is registered with the rig's
  source, and the rig's source compares only the watched channels.

## Editing a driven value

### What happens today
- **A write to a path writes the stored value,** and "doesn't see the driven one" (`scene-evaluation.md`). On
  a driven channel the write succeeds and nothing on screen moves.
- **A drag leaves a driven channel out.** "`applyDelta` and drags never fail on a driven or locked channel.
  The solver sees the driven value, the free channels do what they can, and the object is counted in
  `driven` or `locked`." (`scene-evaluation.md`)
- Leaving a channel out is right for a channel that a graph computes. It is wrong for a keyed channel, because
  an animator moves animated controls all day.

### A hold
- **An edit of a target that curves drive goes into a hold.** A hold is a value kept beside the stored value,
  for one target. While a target is held, its evaluated value is the held value.
- **The edit doesn't write the stored value.** The layers of an animation mix with the stored value
  ([part 2](02-curves-and-actions.md), "How layers mix"). A write to the stored value would therefore move the
  target at every other time as well.
  - An earlier version of this design wrote the stored value. The first pressure test showed that a key
    under an ADD layer then recorded nothing ([What was checked](what-was-checked.md)).
- The curves still exist while a target is held, and they are still evaluated for other times.
- **An edit starts from the evaluated value.** `applyDelta` already does: it "reads the overrides once, at
  its start" (`scene-evaluation.md`).
- **A target that a rig's output or a driver graph drives takes no hold.** Nothing can turn a hand-set value
  back into the inputs of a graph.

### Which call does what
- **`setValue` keeps its meaning and writes the stored value,** as `getValue` reads the stored value. On a
  target that curves drive, the stored value is the base that the layers mix with.
  - Such a write can leave the picture unchanged. forgedcc's headless mode should tell the caller, in a
    notice, that the target is driven.
- **`setEvaluated` edits the value that a person sees.** The call has three cases:
  - On a target that nothing drives, it writes the stored value.
  - On a target that curves drive, it sets a hold.
  - On a target that a rig's output or a driver graph drives, it is refused, and the Status names the source.
- **The scene's commands take the same three cases.** `applyDelta`, `setWorld` and a drag ask the provider
  about each channel. A channel that can be held counts as free, and its new value goes into a hold. A channel
  that a graph or a rig's output drives is left out and counted in `driven`, as today.
- A gizmo, a property sheet and a script that poses a character use `setEvaluated` or the commands.

### Undo of a held edit
- **The undo record keeps the target, the scene, the tick, and the hold before and after the edit.** The
  hold before the edit may be "none". Undo and redo set the hold to the recorded state, and they write no
  stored value.
- **A hold belongs to the scene and the tick at which it was made** ("When a hold applies and ends", below).
  Undo and redo of a held edit therefore apply only while that scene is at the record's tick. At another tick
  the step changes nothing, because the hold that the step concerns was dropped when the time changed.
  - A host that records each change of time as an undo step never meets the other tick. Steps are undone in
    reverse order, so the scene is back at the record's tick when the held edit's turn comes.
- **One step may set holds and also write stored values.** A drag of a control with one keyed channel and one
  channel without curves does both. Undo and redo of such a step apply its stored values at any time, and
  they apply its holds only at the record's tick.

### When a hold applies and ends
- **A hold applies whenever values are evaluated for the hold's scene at the hold's tick.** The reason for the
  evaluation makes no difference. A picture that asks for the document's own frame shows the hold, as a
  picture without a frame does.
- **An evaluation for another tick or another scene doesn't apply the hold, and doesn't end it.** A host may
  evaluate another frame for a picture and return ([part 6](06-hosts-and-agents.md), "forgedcc"), and a host
  with two scenes evaluates them in turn. The hold is in place when its scene is next evaluated at its tick.
- **A hold ends in three ways:** a key is set from the held value, the frame of the hold's scene changes, or
  a command clears the hold.
  - Setting a key writes the held value into the layer being edited, at the current time
    ([part 2](02-curves-and-actions.md), "Keying"). The key command's undo record keeps the hold that the
    command ended. Undoing the key at the key's tick brings the held value back.
  - With auto-key, the end of a gesture sets the keys.
  - The frame changes when a command or the host's transport sets `scene.frame`. A host may also set the
    frame only to draw another time, and then set it back. The host tells coredcc so, and the hold stays
    ([part 6](06-hosts-and-agents.md), "forgedcc").
- **No hold lasts across a change of its scene's frame.** If one did, a pose would depend on earlier edits,
  and two requests for one frame could give two answers ([part 5](05-evaluation-and-speed.md)).
- **Holds are not saved in files.** A hold means only that a person changed the value at the current time and
  hasn't keyed it yet.

### What coredcc needs for holds
- `setEvaluated`, beside `getEvaluated`.
- A source that says, for each of its targets, whether an edit is held or refused.
- A third answer for a channel in the scene's commands, beside free and driven. The commands' undo records
  hold stored values today, and they would gain the holds.

## Time
These parts exist today (`scene/scene.h`, `props/unit_settings.h`):
- `Scene::frame`, a double that may have a fraction, saved with the scene.
- `UnitSettings::rate`, a `FrameRate` of two integers (24/1 by default), and `startFrame`.
- `Scene::time()`, in seconds: `(frame - startFrame) * den / num`.
- `OverrideProvider` is asked with `double time`, in seconds.
- A scene has no frame range and no playback state.

This design adds the following:
- **A key's time is a whole number of ticks. A second has 705,600,000 ticks.**
  - 705,600,000 divides evenly by 24, 25, 30, 48, 50, 60 and 120 frames a second, by the NTSC rates
    (a frame at 24000/1001 is 29,429,400 ticks), and by 44,100 and 48,000 samples a second.
  - A tick count is an int64, which is enough for 414 years.
  - Seconds in a double were turned down because 1/24 has no exact double. The question "is there a key on
    this frame" would then need a tolerance, and the error grows once clips are offset and scaled.
  - Frame numbers were turned down because a change of the frame rate would move every key.
- **The existing API keeps seconds.** The animation source rounds a time to the nearest tick.
  - A time that lies on a frame rounds to that frame's exact tick when the time is within about 20 days of
    time 0. Computing the time in doubles takes three rounded operations, and their errors add up to about
    0.02 ticks after one day. A test has to cover this.
  - A rate that doesn't divide the tick count (23 frames a second, for example) puts frames between ticks.
    A frame's tick is then its rounded time. Every caller uses the same rounding function, so a key set on a
    frame is found on that frame.
- **Times between frames are ordinary.** A renderer that averages samples over a shutter asks for them.
- **A scene gets a frame range:** a first and a last frame, and a preview range. Playing, looping and
  dropping frames are the host's job ([part 6](06-hosts-and-agents.md)).

## What has to change in the scene evaluator
Two parts of today's code would cost a frame more than the animation itself:

1. **A change of time forces a full pass.** The reason given is that "models may read the time without saying
   so" (`scene-evaluation.md`). A full pass is measured at 21.3 ms for 100,000 objects. A pass after one
   object moved takes 2.6 ms.
   - Proposed: a transform type says whether its model reads the time. None of the three built-in types
     needs to read it.
   - When no type in use reads the time, a change of time alone doesn't cause a full pass. The sources notify
     the objects whose channels moved, and only those objects are evaluated.
2. **A second source can't work through `SceneDrivers::setInner` as it is today.**
   - The inner provider's `prepare` is never called, so the inner provider can't compute ahead and can't say
     which objects it drives.
   - With an inner provider, `driven.all` is true, so every object is asked on each pass. The guide puts a
     provider call for each object at 0.2 to 1 ms a pass for 100,000 objects, even when the provider does
     nothing.
   - Proposed: the Library keeps an ordered list of providers in place of a single one. Each provider gets
     `prepare`, and their driven sets are joined. When two providers drive a channel, the later one wins.
   - A smaller fix is also possible: `SceneDrivers` passes `prepare` on to the inner provider and joins the
     two driven sets.

### The order of sources in a frame
The order is fixed, because each source reads what the sources before it made:
1. **Curves.** They need only the time.
2. **Rigs.** They read control values, and the states of objects and of other rigs.
3. **Driver graphs.** They read objects' states, which may now come from a rig.

- **The curve and rig sources notify their objects before the driver graphs run.** A graph that reads such an
  object is then evaluated in the same frame: "An inner provider notifies its objects with kDrivenAspect (or
  any aspect): graphs that read them are evaluated again" (`drive/drive.h`). The table publishes at the same
  point, for a graph that reads a driven member. It publishes again after the graphs, for the members that a
  graph drove.
- **A rig can't read what a driver graph computes in the same frame,** because the graphs run after the rigs.
  Four kinds of binding therefore give a diagnostic that names the graph:
  - an input bound to an object that a driver graph drives;
  - an input bound to an object that has such an object among its ancestors;
  - an input that is a place in the world, when a graph drives the character's own object or one of its
    ancestors. A rig brings such an input into its own space with the character's world transform
    ([part 3](03-rigs.md));
  - an input bound to a joint or socket of another character, when a graph drives that character's object
    or one of its ancestors. A joint's matrix is relative to its character's object.
- A rigger has two ways to resolve that diagnostic: move the driver into the rig's graph, or drive the
  object from the rig.
- **A driver graph can't drive a channel of a control,** for the same reason. `scene.drive.property`
  refuses such a target, and the driver belongs in the rig's graph.

## Drivers for any property
Milestone 6 pairs animation with "drivers for any property". With the table in place, a driver for a property
is a small addition and not a second system:
- A node `scene.drive.property`, beside `scene.drive.<kind>`, writes a target in the table as the third source.
- A node that reads a member's evaluated value lets a graph follow an animated property.
- The graph evaluator stays what it is, "for the small graphs that drive a scene" (decision 10). A driver
  inside a rig is a node of the rig's graph, and runs at the rig's speed.
