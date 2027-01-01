# 1. Driven values and time

What a value is when something computes it, who may compute it, how a reader gets it, what happens when a
person edits it, and what time is. The strategy calls this "the real design work": driving any property by
datapath, not only object channels (§6).

Part of [the animation and rigging design](README.md). Nothing here is built.

## Terms
- **Stored value:** what the block holds. A save writes it, and undo records it.
- **Driven value:** a value that a source computes for a member, at a time.
- **Evaluated value:** the driven value where there is one, and the stored value elsewhere.
- **Source:** what computes driven values. There are three: animation curves, rigs, and the driver graphs
  that exist today.
- **Target:** one member of one block, or one component of a vector member.

coredcc uses "driven" for object channels already (`kDrivenAspect`, `OverrideProvider::Driven`). This design
uses the same word for every member.

## The rule that stays
- **A driven value never replaces a stored one.** `scene/overrides.h` says it for channels: "A driven
  channel's stored value stays what it is: the commands don't write it." This design keeps that rule for every
  member.
- The other way is to write each frame's values into the blocks, as Blender does. It was turned down because:
  - A save would write the values of whichever frame the document was at. forgedcc's saves reuse what didn't
    change, and after a scrub every animated block would count as changed.
  - `BlockSnapshot` undoes by a block's bytes, so the playhead's position would get into undo steps.
  - Worker threads can't write blocks, since the public API is for the main thread only. Cached playback
    needs values for other times than the current one.

## Three kinds of target

| Kind | Example | Where the driven value is | Who reads it |
|---|---|---|---|
| A channel of an object's transform | `objects["cam"].location[0]` | `ChannelOverrides`, through `OverrideProvider` (exists) | `evaluateScene`, `computeState`, the commands |
| A channel of a rig's control | `objects["hero"].pose.controls["hand_L"].rotation[1]` | the rig instance's input buffer ([part 3](03-rigs.md)) | the rig's program |
| Any other member | `lights["key"].illuminance`, `materials["skin"].custom["wet"].value` | the `DrivenValues` table (new) | whoever reads the member |

- **Most channels of a production scene are control channels,** thousands for each character. They go from the
  curves to the rig in flat buffers and never touch the Library during a frame.
- **Other members are tens to hundreds.** Their way may be general and cost a little more.
- All three are addressed by datapath in an action ([part 2](02-curves-and-actions.md)). Which kind a path
  means is found once, when the action is bound.

## The `DrivenValues` table
The new piece. One for each Library, on the main thread, in `api/` because it is about members.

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

The sketch shows the shape, not the final signatures.

- **A target is resolved once, not every frame.**
  - `ResolvedPath` can't be kept: it "holds raw pointers into live data" (`api/resolve.h`), and nothing checks
    whether one is still valid.
  - The durable address is its `canonical`, a `StableRef`. `addTarget` keeps that, with what it learned of the
    member: its kind, how many components, its range, and the aspects it posts.
  - Targets are resolved again when the ChangeBus's epoch moves, which is what watchers do today.
- **A frame does no datapath work.** A source calls `set` with an index and numbers. `setValue` isn't used: it
  copies the whole `PropertyDef` on each write, writes the stored value, and is Busy while a graph evaluates.
- **Which values may be driven:** Bool, Int, Float, Enum, Vec2, Vec3, Vec4, Quat and Mat4, all as doubles. A
  double holds an Int exactly up to 2^53.
  - Strings, pointers, lists, structs and bytes are not driven. A member inside a list or a struct value (a
    color ramp's stop) may follow later: `ResolvedPath::Inside` addresses one, and the table's key would grow by
    those steps.
- **Sources have an order,** and the later one wins for a component: curves, then rigs, then driver graphs.
  That is today's rule for channels, "the graphs win where both drive a channel" (`drive/drive.h`).

## Who may be driven: the `Animatable` flag
- `PropAccess::Animatable` exists (`props/kind.h`), is written to files and shown in a member's meta, and
  nothing acts on it.
- **This design gives it a meaning: the flag is a promise by the code that owns the member.** It says that
  every reader of that member reads the evaluated value.
- `addTarget` refuses a member without the flag, and the channel gets a diagnostic. So a curve can't be bound
  to a member that would ignore it.
- A custom property's `value` is an ordinary member, so it can carry the flag. Its readers are scripts and
  graphs, and both have an evaluated read (below).

## How a reader gets the evaluated value
Three kinds of reader, and each needs its own way in:

1. **Datapath readers** (a property sheet, a script, a watcher).
   - `getValue` keeps its meaning and gives the stored value. `scene-evaluation.md` says so for channels today:
     "Setting a path writes the stored value and doesn't see the driven one."
   - `getEvaluated` is new. It also answers for an object's channel, by asking the `OverrideProvider`, so one
     call covers all three kinds of target.
   - A watcher gets an option to follow the evaluated value. `publish` posts to the ChangeBus, so such a
     watcher fires during playback.
   - In TS: `get(ctx, path, {evaluated: true})`.
2. **Native readers of a block's data** (forgedcc's extractor reading a `render.Light`). They read C++ structs,
   not datapaths, so `getEvaluated` doesn't reach them.
   - The kit that owns the type gives an evaluated read: a function that copies the values its readers need
     and puts the driven ones over them.
   - For a member declared with `addField` (a plain field), coredcc can offer a helper that applies
     `DrivenValues::of(block)` to a copy of the struct, through the member's own accessor. To be confirmed in
     code.
   - A member with a computed setter is handled by its kit, or doesn't get the flag.
3. **Graphs.** A driver graph that reads a block sees stored values today. A node that reads the evaluated
   value belongs with "drivers for any property" (below).

## Notifications
- `publish` compares each target with what it had, and posts
  `ChangeBus::notify(owner, member, aspects | kDrivenAspect)` for those that moved.
- `kDrivenAspect` tells a listener that the stored data didn't change. The save state and undo ignore it.
- **The member's own aspects decide what the change costs.** `ApiMember::posts(aspects)` exists (A7, stage W1),
  but no member of the data model is tagged yet (stage W3 was put off).
  - An untagged member posts every aspect, as a write to it does today. Animating it each frame then costs
    what editing it each frame costs.
  - So cheap animation of properties depends on A7's tagging, for the members that get the flag.
- Control channels post nothing. A rig's results are versioned and polled, as render geometry is
  ([part 4](04-deformation.md)).

## Editing a driven value
Today a command leaves a driven channel out. That is right for a channel that a graph computes, and wrong for
a keyed one: an animator moves an animated control all day.

- **Rule: an edit of a target that curves drive starts from the evaluated value, writes the stored value, and
  puts a hold on the target.**
  - While a target is held, its evaluated value is the stored one. The curves still exist and are still
    evaluated for other times.
  - Starting from the evaluated value is what a drag does already: it "reads overrides once, at its start"
    (`scene-evaluation.md`).
- **The write is an ordinary write,** through the paths and commands that exist, with their undo. Undo puts the
  stored value back to the evaluated value the edit started from. The target stays held, and shows what it
  showed before the edit.
- **A hold ends** when a key is set from it, when the time changes, or by a command.
  - Setting a key copies the held value into the layer being edited, at the current time
    ([part 2](02-curves-and-actions.md), "Keying").
  - With auto-key, the end of a gesture sets the keys.
  - A host setting keeps holds across a change of time, for people and agents who pose first and key later.
- **Holds are not saved.** They say only that a stored value is newer than its curve, at this time.
- **A target that a rig's output or a driver graph drives takes no hold.** The write is refused, and the Status
  names the source. That is today's behaviour with a better message.
- What this asks of coredcc: a source says, for each target, whether a write is held or refused. The commands
  and `setValueUndo` ask before they leave a driven target out.

## Time
What exists (`scene/scene.h`, `props/unit_settings.h`):
- `Scene::frame`, a double that may have a fraction, saved with the scene.
- `UnitSettings::rate`, a `FrameRate` of two integers (24/1 by default), and `startFrame`.
- `Scene::time()`, in seconds: `(frame - startFrame) * den / num`.
- `OverrideProvider` is asked with `double time`, in seconds.
- There is no frame range, and no playback state.

What this design adds:
- **Key times are whole ticks, 705,600,000 to a second.**
  - That number divides evenly by 24, 25, 30, 48, 50, 60 and 120 frames a second, by the NTSC rates
    (24000/1001 is 29,429,400 ticks a frame), and by 44,100 and 48,000 samples a second.
  - A tick is an int64, which covers 414 years.
  - Why not seconds in a double: 1/24 has no exact double, and the question "is there a key on this frame"
    then needs a tolerance, which drifts once clips are offset and scaled.
  - Why not frames: changing the rate would move every key.
- **The existing API keeps seconds.** The animation source rounds a time to the nearest tick.
  - For a time that is on a frame, the rounding gives that frame's tick exactly, within about 20 days of time
    0. The three roundings of a double add up to 0.02 ticks after one day. A test has to cover it.
  - A rate that doesn't divide the tick count (23 frames a second) puts frames between ticks. A frame's tick
    is then its rounded time, by the same function everywhere, so a key set on a frame is found on it.
- **Times between frames are ordinary.** A renderer that averages samples over a shutter asks for them.
- **A scene gets a frame range** (first and last frame, and a preview range). Playing, looping and dropping
  frames are the host's ([part 6](06-hosts-and-agents.md)).

## What has to change in the scene evaluator
Two things in today's code cost a frame more than the animation does:

1. **A change of time forces a full pass.** The reason given is that "models may read the time without saying
   so" (`scene-evaluation.md`). It is measured at 21.3 ms for 100,000 objects, against 2.6 ms when one object
   moved.
   - Proposed: a transform type says whether its model reads the time. None of the three built-in ones needs
     to.
   - When no type in use reads it, a change of time is no reason for a full pass. The sources notify the
     objects whose channels moved, and only those are evaluated.
2. **`SceneDrivers::setInner` is not enough for a second source.**
   - The inner provider's `prepare` is never called, so it can't compute ahead or say which objects it drives.
   - With an inner provider, `driven.all` is true, so every object is asked each pass. The guide puts a
     provider call for each object at 0.2 to 1 ms a pass for 100,000 objects, even when it does nothing.
   - Proposed: the Library keeps an ordered list of providers in place of one. Each gets `prepare`, and the
     driven sets are joined. A later provider wins a channel.
   - The smaller fix is to have `SceneDrivers` pass `prepare` on and join the two sets.

### The order of sources in a frame
Fixed, since each reads what the ones before it made:
1. **Curves.** They need only the time.
2. **Rigs.** They read control values, and the states of objects and of other rigs.
3. **Driver graphs.** They read objects' states, which may now come from a rig.

- **A rig can't read an object that a driver graph drives,** because the graph runs later. Binding such an
  input gives a diagnostic that names the graph.
- The two ways out are to move that driver into the rig's graph, or to drive the object from the rig.

## Drivers for any property
Milestone 6 pairs animation with "drivers for any property". With the table, a driver is a small addition
and not a second system:
- A node `scene.drive.property`, beside `scene.drive.<kind>`, writes a target in the table as the third source.
- A node that reads a member's evaluated value lets a graph follow an animated property.
- The graph evaluator stays what it is, "for the small graphs that drive a scene" (decision 10). A driver
  inside a rig is a node of the rig's graph, and runs at the rig's speed.
