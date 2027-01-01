# 1. Driven values and time

This part covers values that something computes: what such a value is, who may compute it, how a reader gets
it, what happens when a person edits it, and how time is counted. The strategy calls driving any property by
datapath "the real design work" (§6). Today only an object's channels can be driven.

Part of [the animation and rigging design](README.md). Nothing here is built.

## Terms
- **Stored value:** the value that the block holds. A save writes it, and undo records it.
- **Driven value:** a value that a source computes for a member, at a time.
- **Evaluated value:** the driven value where a member has one, and the stored value elsewhere.
- **Source:** the code that computes driven values. There are three sources: animation curves, rigs, and the
  driver graphs that exist today.
- **Target:** one member of one block, or one component of a vector member.

coredcc already uses "driven" for object channels (`kDrivenAspect`, `OverrideProvider::Driven`). This design
uses the same word for every member.

## Driven values are kept beside stored values
- **A driven value never replaces a stored one.** `scene/overrides.h` states this rule for channels: "A driven
  channel's stored value stays what it is: the commands don't write it." This design applies the rule to
  every member.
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
| A channel of a rig's control | `objects["hero"].pose.controls["hand_L"].rotation[1]` | the rig instance's input buffer ([part 3](03-rigs.md)) | the rig's program |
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
  ChangeAspects aspects;   // what a change of it posts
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
  /** Posts one notification for each member whose evaluated value moved. */
  void publish(ChangeBus &bus);
};

/** The evaluated value at a path: the driven components over the stored value. */
Result<PropValue> getEvaluated(Context &ctx, const ResolvedPath &rp);
```

The sketch shows the shape of the API, not its final signatures.

- **A target's path is resolved when the target is registered.** No frame resolves a path.
  - A `ResolvedPath` can't be kept between frames. It "holds raw pointers into live data" (`api/resolve.h`),
    and nothing checks whether a kept one is still valid.
  - A `ResolvedPath` has a durable address, its `canonical` member, which is a `StableRef`. `addTarget` keeps
    the `StableRef` and what it learned about the member: its kind, its number of components, its range, and
    the aspects it posts.
  - Targets are resolved again when the ChangeBus's epoch moves. Watchers do the same today.
- **A frame does no datapath work.** A source calls `set` with an index and numbers. Sources don't call
  `setValue`, because `setValue` copies the whole `PropertyDef` on each write, writes the stored value, and
  returns Busy while a graph evaluates.
- **These kinds of value may be driven:** Bool, Int, Float, Enum, Vec2, Vec3, Vec4, Quat and Mat4. The table
  holds all of them as doubles. A double holds an Int exactly up to 2^53.
  - Strings, pointers, lists, structs and bytes are not driven.
  - A member inside a list or a struct value (a color ramp's stop, for example) could be added later.
    `ResolvedPath::Inside` addresses such a member, and the table's key would grow by the steps inside it.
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
- A custom property's `value` is an ordinary member, so it can carry the flag. Its readers are scripts and
  graphs, and both get an evaluated read (below).

## How a reader gets the evaluated value
There are three kinds of reader, and each needs its own way to the evaluated value:

1. **Datapath readers** (a property sheet, a script, a watcher).
   - `getValue` keeps its meaning and gives the stored value. `scene-evaluation.md` says the same about
     channels today: "Setting a path writes the stored value and doesn't see the driven one."
   - `getEvaluated` is new. It also answers for an object's channel, by asking the `OverrideProvider`, so one
     call covers all three kinds of target.
   - A watcher gets an option to follow the evaluated value. `publish` posts to the ChangeBus, so a watcher
     with that option fires during playback.
   - In TS: `get(ctx, path, {evaluated: true})`.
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
- `publish` compares each target's new value with its previous one. For each target that moved, it posts
  `ChangeBus::notify(owner, member, aspects | kDrivenAspect)`.
- `kDrivenAspect` tells a listener that the stored data didn't change. The save state and undo ignore
  notifications that carry it.
- **The member's own aspects decide what the change costs.** `ApiMember::posts(aspects)` exists (A7, stage W1),
  but no member of the data model is tagged yet (stage W3 was put off).
  - An untagged member posts every aspect, as a write to it does today. Animating an untagged member each
    frame then costs as much as editing it each frame.
  - So cheap animation of properties depends on A7's tagging, for the members that get the flag.
- Control channels post nothing. A rig's results are versioned and polled, as render geometry is
  ([part 4](04-deformation.md)).

## Editing a driven value
Today a command skips a driven channel. Skipping is right for a channel that a graph computes. It is wrong for
a keyed channel, because an animator moves animated controls all day.

- **An edit of a target that curves drive does three things:** it starts from the evaluated value, it writes
  the stored value, and it puts a hold on the target.
  - While a target is held, its evaluated value is the stored value. The curves still exist and are still
    evaluated for other times.
  - A drag already starts from the evaluated value: it "reads overrides once, at its start"
    (`scene-evaluation.md`).
- **The write is an ordinary write** through the existing paths and commands, with their undo.
  - The undo record also says whether the edit made the hold.
  - Undoing the edit restores the stored value. If the edit made the hold, undo also removes the hold, and
    the target shows the curve's value again.
- **A hold ends** when a key is set from the held value, when the time changes, or when a command clears it.
  - Setting a key copies the held value into the layer being edited, at the current time
    ([part 2](02-curves-and-actions.md), "Keying").
  - With auto-key, the end of a gesture sets the keys.
  - A host setting keeps holds across a change of time, for people and agents who pose first and key later.
- **Holds are not saved in files.** A hold means only that a person changed the value at the current time and
  hasn't keyed it yet.
- **A target that a rig's output or a driver graph drives takes no hold.** A write to such a target is
  refused, and the Status names the source. Today's behaviour is the same, with a less helpful message.
- coredcc needs one addition for holds: a source says, for each target, whether a write is held or refused.
  The commands and `setValueUndo` ask the source before they skip a driven target.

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

- **A rig can't read an object that a driver graph drives,** because the graph runs after the rig. Binding
  such an input gives a diagnostic that names the graph.
- A rigger has two ways to resolve that diagnostic: move the driver into the rig's graph, or drive the
  object from the rig.

## Drivers for any property
Milestone 6 pairs animation with "drivers for any property". With the table in place, a driver for a property
is a small addition and not a second system:
- A node `scene.drive.property`, beside `scene.drive.<kind>`, writes a target in the table as the third source.
- A node that reads a member's evaluated value lets a graph follow an animated property.
- The graph evaluator stays what it is, "for the small graphs that drive a scene" (decision 10). A driver
  inside a rig is a node of the rig's graph, and runs at the rig's speed.
