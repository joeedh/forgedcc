/* Materials by name (docs/plans/2026-12-24-object-materials.md, sections 2 and 3): render.MaterialSlot and
 * materialForName, in a bare Runtime with only the kit `render`.
 *
 *   forgedcc_material_names_tests <case>
 *
 * - rule: each step of materialForName against the next, on an object and its data.
 * - missing: what the rule skips: a deleted material until its undo, a pair without a material, two materials with
 *   one name, a name in other letters. The empty name.
 * - assign: `render.material.assign` with a name: a slot, a pair, a change, a removal, each undone and redone.
 * - remembered: a second call without `name` doesn't get the first one's.
 * - path: `named` on the datapath, read, written, undone and watched.
 * - v1: the document saved before a slot held names. save: pairs written, read and written again.
 * - damaged: a slot whose names are empty, twice or out of order stays unread.
 * - copies: an object, its data and a material duplicated and deleted.
 *
 * `write_slots <file>` wrote tests/data/renderkit_slots_v1.coredcc, once, before a slot held names. */
#include "bare.h"

#include "renderkit/renderkit.h"

#include "coredcc/api/change_bus.h"

using namespace coredcc;
using namespace renderkitTests;

namespace {

/* What the kept document says of its slots, in the text beside it. */
const char *const kSlotsV1 =
    "renderkit_slots_v1.coredcc: written by forgedcc_material_names_tests write_slots on 2026-12-24, before "
    "render.MaterialSlot held names (payload version 1), in a bare Runtime with only the kit `render`.\n\n"
    "Materials: Red, Blue\n"
    "Own: an object whose own slot has Red; its data, the light Own, has a slot with Blue\n"
    "Shared: an object without a slot; its data, the light Shared, has a slot with Blue\n"
    "Emptied: an object whose slot was emptied; its light has no slot\n"
    "Plain: an object and a light without slots\n";

int writeSlots(const char *path)
{
  Bare b;
  for (const char *call : {"render.material.new(name='Red' baseColor=(1.0, 0.0, 0.0))",
                           "render.material.new(name='Blue' baseColor=(0.0, 0.0, 1.0))",
                           "render.light.newObject(name='Own')",
                           "render.light.newObject(name='Shared')",
                           "render.light.newObject(name='Emptied')",
                           "render.light.newObject(name='Plain')"})
  {
    checkOk(invoke(b.ctx, call).status(), call);
  }
  const BlockHandle red = b.named(renderkit::kMaterialType, "Red"), blue = b.named(renderkit::kMaterialType, "Blue");
  auto assign = [&](const char *type, const char *name, BlockHandle material) {
    checkOk(b.run(renderkit::kAssignMaterialCommand, {{"target", b.named(type, name)}, {"material", material}}), name);
  };
  assign(kObjectType, "Own", red);
  assign(renderkit::kLightType, "Own", blue);
  assign(renderkit::kLightType, "Shared", blue);
  assign(kObjectType, "Emptied", red);
  assign(kObjectType, "Emptied", BlockHandle());
  const litestl::util::Vector<uint8_t> bytes = saved(b);
  auto put = [](const std::string &to, const void *data, size_t size) {
    FILE *f = fopen(to.c_str(), "wb");
    const bool ok = f != nullptr && fwrite(data, 1, size, f) == size;
    if (f != nullptr) {
      fclose(f);
    }
    return ok;
  };
  CHECK(put(path, bytes.data(), size_t(bytes.size())));
  CHECK(put(std::string(path) + ".txt", kSlotsV1, strlen(kSlotsV1)));
  CHECK(loaded(std::span<const uint8_t>(bytes.data(), size_t(bytes.size())), "read back") != nullptr);
  return failures == 0 ? 0 : 1;
}

/* ---- what the cases share ---- */

using renderkit::FoundMaterial;
using renderkit::MaterialFrom;
using renderkit::MaterialsByName;
using renderkit::MaterialSlot;

Status assign(Bare &b, BlockHandle target, BlockHandle material, const char *name = "")
{
  const CommandDef *def = b.rt.ext<CommandRegistry>().find(renderkit::kAssignMaterialCommand);
  PropertyBag in = def->newInputs();
  CDCC_TRY(in.set("target", coredcc::detail::pointerTo(b.lib, target)));
  CDCC_TRY(in.set("material", material ? coredcc::detail::pointerTo(b.lib, material) : PropValue()));
  CDCC_TRY(in.set("name", PropValue::ofString(name)));
  return b.ex.run(b.ctx, *def, std::move(in)).status();
}

/* A slot as text: `single=Red brick=Blue roof=-`, with - for a material that isn't there; `no slot` without one. */
std::string slotText(const Bare &b, BlockHandle h)
{
  const MaterialSlot *slot = renderkit::materialSlotOf(b.lib, h);
  if (slot == nullptr) {
    return "no slot";
  }
  auto name = [&](const RefCell &cell) {
    const BlockHandle m = b.lib.resolveRef(cell);
    return std::string(renderkit::materialOf(b.lib, m) ? b.lib.get(m)->name().c_str() : "-");
  };
  std::string out = "single=" + name(slot->material);
  for (const renderkit::NamedMaterial &pair : slot->named) {
    out += std::string(" ") + pair.name.c_str() + "=" + name(pair.material);
  }
  return out;
}

void checkText(const std::string &got, const std::string &want, const char *what, int line)
{
  if (got != want) {
    printf("FAILED (line %d): %s: '%s', not '%s'\n", line, what, got.c_str(), want.c_str());
    failures++;
  }
}
#define SLOT(b, h, want) checkText(slotText(b, h), want, #h, __LINE__)

/* What materialForName says, as text: `Red ObjectPair`, with `several` after it when it says so. */
std::string foundText(const Bare &b, BlockHandle object, BlockHandle data, std::string_view name)
{
  static const char *const kFrom[] = {"ObjectPair", "DataPair", "Name", "Object", "Data", "None"};
  const FoundMaterial f = renderkit::materialForName(b.lib, object, data, name, MaterialsByName(b.lib));
  std::string out = std::string(f.material ? b.lib.get(f.material)->name().c_str() : "-") + " " + kFrom[int(f.from)];
  return f.several ? out + " several" : out;
}
#define FOUND(name, want) checkText(foundText(b, object, data, name), want, "the material for '" name "'", __LINE__)

BlockHandle newMaterial(Bare &b, const char *name)
{
  Result<PropertyBag> out = invoke(b.ctx, std::string("render.material.new(name='") + name + "')");
  checkOk(out.status(), name);
  return b.named(renderkit::kMaterialType, name);
}

void newLight(Bare &b, const char *name)
{
  checkOk(invoke(b.ctx, std::string("render.light.newObject(name='") + name + "')").status(), name);
}

int liveOf(const Bare &b, const char *type)
{
  int n = 0;
  b.lib.forEachOfType(TypeId::of(type), [&](BlockHandle h) { n += b.lib.get(h)->state() == BlockState::Live; });
  return n;
}

/* ---- the rule ---- */

void testRule()
{
  Bare b;
  newLight(b, "Lamp"); /* a light is object data, as a mesh is */
  const BlockHandle object = b.named(kObjectType, "Lamp"), data = b.named(renderkit::kLightType, "Lamp");
  const BlockHandle ofPair = newMaterial(b, "OfPair"), ofDataPair = newMaterial(b, "OfDataPair");
  const BlockHandle ofObject = newMaterial(b, "OfObject"), ofData = newMaterial(b, "OfData");
  FOUND("brick", "- None");
  FOUND("", "- None");

  /* From the last step to the first, so that each new one wins over all that were there. */
  checkOk(assign(b, data, ofData), "the data's single material");
  FOUND("brick", "OfData Data");
  checkOk(assign(b, object, ofObject), "the object's single material");
  FOUND("brick", "OfObject Object");
  newMaterial(b, "brick");
  FOUND("brick", "brick Name");
  checkOk(assign(b, data, ofDataPair, "brick"), "the data's pair");
  FOUND("brick", "OfDataPair DataPair");
  checkOk(assign(b, object, ofPair, "brick"), "the object's pair");
  FOUND("brick", "OfPair ObjectPair");

  /* Another name finds neither the pairs nor the material called brick, and nor does no name. */
  FOUND("roof", "OfObject Object");
  FOUND("", "OfObject Object");

  /* The data alone, and an object without data. */
  checkText(foundText(b, BlockHandle(), data, "brick"), "OfDataPair DataPair", "the data alone", __LINE__);
  checkText(foundText(b, object, BlockHandle(), "roof"), "OfObject Object", "no data", __LINE__);

  /* The single material, as before: names don't change it. */
  CHECK(renderkit::assignedMaterial(b.lib, object, data) == ofObject);
  CHECK(renderkit::assignedMaterial(b.lib, BlockHandle(), data) == ofData);
}

void testMissing()
{
  Bare b;
  newLight(b, "Lamp");
  const BlockHandle object = b.named(kObjectType, "Lamp"), data = b.named(renderkit::kLightType, "Lamp");
  const BlockHandle red = newMaterial(b, "Red"), blue = newMaterial(b, "Blue"), grey = newMaterial(b, "Grey");
  checkOk(assign(b, object, red, "brick"), "the object's pair");
  checkOk(assign(b, data, blue, "brick"), "the data's pair");
  checkOk(assign(b, object, grey), "the object's single material");
  FOUND("brick", "Red ObjectPair");

  /* Deleted, a material is skipped at each step; its undo brings it back. */
  checkOk(b.run(kDeleteBlockCommand, {{"block", red}}), "deleting Red");
  FOUND("brick", "Blue DataPair");
  SLOT(b, object, "single=Grey brick=-");
  checkOk(b.run(kDeleteBlockCommand, {{"block", blue}}), "deleting Blue");
  FOUND("brick", "Grey Object");
  checkOk(b.run(kDeleteBlockCommand, {{"block", grey}}), "deleting Grey");
  FOUND("brick", "- None");
  for (const char *want : {"Grey Object", "Blue DataPair", "Red ObjectPair"}) {
    checkOk(b.history.undo(b.ctx), "undoing a delete");
    checkText(foundText(b, object, data, "brick"), want, "after an undo", __LINE__);
  }
  checkOk(b.lib.auditRelations(), "the relations after deletes and undos");

  /* A pair without a material stays, and is skipped. */
  MaterialSlot *slot = static_cast<MaterialSlot *>(b.lib.attachment(object, TypeId::of(renderkit::kMaterialSlotType)));
  checkOk(b.lib.writeRef(object, slot->named[0].material, BlockId()), "clearing the pair");
  SLOT(b, object, "single=Grey brick=-");
  FOUND("brick", "Blue DataPair");

  /* The document's materials by name: exactly that name, and only when one alone has it. */
  FOUND("tile", "Grey Object");
  const BlockHandle tile = newMaterial(b, "tile");
  FOUND("tile", "tile Name");
  FOUND("Tile", "Grey Object");
  FOUND("til", "Grey Object");
  FOUND("tiles", "Grey Object");
  newMaterial(b, "tile");
  CHECK(liveOf(b, renderkit::kMaterialType) == 5);
  FOUND("tile", "Grey Object several");
  bool several = false;
  const MaterialsByName names(b.lib);
  CHECK(!names.find("tile", &several) && several);
  CHECK(names.find("Red", &several) == red && !several);
  CHECK(!names.find("", &several) && !several);
  CHECK(!names.find("zinc", &several) && !several);
  /* A pair answers before the names are asked. */
  checkOk(assign(b, data, blue, "tile"), "a pair for tile");
  FOUND("tile", "Blue DataPair");
  checkOk(b.history.undo(b.ctx), "undoing the pair");
  FOUND("tile", "Grey Object several");
  /* One of the two deleted, the other one is found. */
  checkOk(b.run(kDeleteBlockCommand, {{"block", tile}}), "deleting one tile");
  FOUND("tile", "tile Name");
  checkOk(b.history.undo(b.ctx), "undoing the delete");
  FOUND("tile", "Grey Object several");
}

/* ---- render.material.assign ---- */

void testAssign()
{
  Bare b;
  newLight(b, "Lamp");
  const BlockHandle object = b.named(kObjectType, "Lamp");
  const BlockHandle red = newMaterial(b, "Red"), blue = newMaterial(b, "Blue");
  const TypeId type = TypeId::of(renderkit::kMaterialSlotType);

  /* Removing a pair from an object without a slot attaches none, and is no undo step. */
  checkNothingToDo(b, "removing what isn't there", [&] { return assign(b, object, BlockHandle(), "brick"); });
  CHECK(!b.lib.hasAttachment(object, type));

  /* Each edit with the slot after it. The names go in out of order: ä is after z in bytes. */
  struct Edit {
    BlockHandle material;
    const char *name;
    const char *after;
  };
  const Edit edits[] = {
      {red, "roof", "single=- roof=Red"},                                      /* a new slot */
      {blue, "brick", "single=- brick=Blue roof=Red"},                         /* a new pair, before the first */
      {red, "\xc3\xa4", "single=- brick=Blue roof=Red \xc3\xa4=Red"},          /* after the last */
      {red, "glass", "single=- brick=Blue glass=Red roof=Red \xc3\xa4=Red"},   /* in the middle */
      {blue, "glass", "single=- brick=Blue glass=Blue roof=Red \xc3\xa4=Red"}, /* changed */
      {red, "", "single=Red brick=Blue glass=Blue roof=Red \xc3\xa4=Red"},     /* the single one */
      {BlockHandle(), "glass", "single=Red brick=Blue roof=Red \xc3\xa4=Red"}, /* removed from the middle */
      {BlockHandle(), "", "single=- brick=Blue roof=Red \xc3\xa4=Red"},
      {BlockHandle(), "\xc3\xa4", "single=- brick=Blue roof=Red"},
      {BlockHandle(), "brick", "single=- roof=Red"},
      {BlockHandle(), "roof", "single=-"},
  };
  std::vector<std::string> states = {slotText(b, object)};
  for (const Edit &e : edits) {
    checkOk(assign(b, object, e.material, e.name), e.after);
    SLOT(b, object, e.after);
    checkOk(b.lib.auditRelations(), e.after);
    states.push_back(slotText(b, object));
    /* Undone and redone at once, too. */
    checkOk(b.history.undo(b.ctx), "undo");
    checkText(slotText(b, object), states[states.size() - 2], "undone", __LINE__);
    checkOk(b.lib.auditRelations(), "the relations after an undo");
    checkOk(b.history.redo(b.ctx), "redo");
    checkText(slotText(b, object), states.back(), "redone", __LINE__);
    checkOk(b.lib.auditRelations(), "the relations after a redo");
    /* The same once more, or a name that the slot doesn't have, is no step. */
    checkNothingToDo(b, "the same again", [&] { return assign(b, object, e.material, e.name); });
    checkNothingToDo(b, "a name that never was there", [&] { return assign(b, object, BlockHandle(), "zinc"); });
    checkText(slotText(b, object), states.back(), "after nothing", __LINE__);
    checkOk(b.lib.auditRelations(), "the relations after nothing");
  }
  for (int round = 0; round < 2; round++) {
    for (size_t i = states.size() - 1; i > 0; i--) {
      checkOk(b.history.undo(b.ctx), "undo");
      checkText(slotText(b, object), states[i - 1], "all undone", __LINE__);
      checkOk(b.lib.auditRelations(), "the relations");
    }
    for (size_t i = 1; i < states.size(); i++) {
      checkOk(b.history.redo(b.ctx), "redo");
      checkText(slotText(b, object), states[i], "all redone", __LINE__);
      checkOk(b.lib.auditRelations(), "the relations");
    }
  }
  CHECK(b.lib.hasAttachment(object, type));

  /* What isn't a material, or can't hold one, is refused with a name as without. */
  CHECK(assign(b, object, object, "brick").code() == StatusCode::FailedPrecondition);
  CHECK(assign(b, red, blue, "brick").code() == StatusCode::FailedPrecondition);
  SLOT(b, object, "single=-");

  /* A purge doesn't take a material that an undo writes back, though nothing uses it now. */
  checkOk(assign(b, object, red, "brick"), "Red");
  b.history.clear(); /* the step that assigned Red keeps it, too */
  checkOk(assign(b, object, blue, "brick"), "Blue instead");
  b.lib.setFlag(red, BlockFlags::FakeUser, false);
  checkOk(b.lib.collect().status(), "a purge");
  checkOk(b.history.undo(b.ctx), "undoing Blue");
  SLOT(b, object, "single=- brick=Red");
}

void testRemembered()
{
  Bare b;
  newLight(b, "House");
  newLight(b, "Table");
  const BlockHandle house = b.named(kObjectType, "House"), table = b.named(kObjectType, "Table");
  const BlockHandle tiles = newMaterial(b, "Tiles"), oak = newMaterial(b, "Oak");
  auto call = [&](BlockHandle target, BlockHandle material, const char *more) {
    auto ref = [&](BlockHandle h) {
      const std::string text = formatRef(b.rt, coredcc::detail::pointerTo(b.lib, h).asPointer());
      return "\"" + text + "\"";
    };
    const std::string line = "render.material.assign(target=" + ref(target) + " material=" + ref(material) + more + ")";
    checkOk(invoke(b.ctx, line).status(), line.c_str());
  };
  call(house, tiles, " name='roof'");
  SLOT(b, house, "single=- roof=Tiles");
  call(table, oak, "");
  SLOT(b, table, "single=Oak");
  /* An empty name is the same as none. */
  call(house, oak, " name=''");
  SLOT(b, house, "single=Oak roof=Tiles");
}

/* ---- the datapath ---- */

void testPath()
{
  Bare b;
  newLight(b, "Lamp");
  const BlockHandle object = b.named(kObjectType, "Lamp");
  const BlockHandle red = newMaterial(b, "Red"), blue = newMaterial(b, "Blue");
  checkOk(assign(b, object, red, "brick"), "brick");
  checkOk(assign(b, object, blue, "white tiles"), "white tiles");
  const std::string slot = "scene.objects[\"Lamp\"].attachments[\"render.MaterialSlot\"]";
  auto material = [&](const std::string &path) {
    Result<PropValue> v = getValue(b.ctx, path + ".material.name");
    return v.ok() ? std::string(v->asString().c_str()) : std::string("error");
  };
  checkText(material(slot + ".named[\"brick\"]"), "Red", "brick's material", __LINE__);
  checkText(material(slot + ".named[\"white tiles\"]"), "Blue", "white tiles' material", __LINE__);
  CHECK(!getValue(b.ctx, slot + ".named[\"roof\"].material").ok());
  Result<PropValue> name = getValue(b.ctx, slot + ".named[\"brick\"].name");
  CHECK(name.ok() && strcmp(name->asString().c_str(), "brick") == 0);
  CHECK(!setValue(b.ctx, slot + ".named[\"brick\"].name", PropValue::ofString("roof")).ok());

  /* A watcher hears writes, the command and undo. */
  ChangeBus &bus = b.rt.ext<ChangeBus>();
  int heard = 0;
  Result<ScopedConnection> w =
      bus.watch(b.ctx, slot + ".named[\"brick\"].material", [&](const PropValue &, const Status &) { heard++; });
  checkOk(w.status(), "watching brick's material");
  int told = 0;
  const OwnerKey owner = OwnerKey::ofBlock(b.lib.get(object)->id());
  ScopedConnection listener = bus.addChangeListener([&](const BusChange &c) { told += c.owner && *c.owner == owner; });
  auto expect = [&](const char *want, int times, int line) {
    bus.flush();
    checkText(slotText(b, object), want, "the slot", line);
    if (heard != times || told == 0) {
      printf(
          "FAILED (line %d): the watcher heard %d, not %d; listeners were told %d times\n", line, heard, times, told);
      failures++;
    }
    told = 0;
    checkOk(b.lib.auditRelations(), "the relations");
  };
  auto write = [&](const std::string &path, BlockHandle to) {
    const PropValue v = to ? coredcc::detail::pointerTo(b.lib, to) : PropValue();
    checkOk(setValueUndo(b.ctx, path, v), path.c_str());
  };
  write(slot + ".named[\"brick\"].material", blue);
  expect("single=- brick=Blue white tiles=Blue", 1, __LINE__);
  checkOk(b.history.undo(b.ctx), "undoing the write");
  expect("single=- brick=Red white tiles=Blue", 2, __LINE__);
  write(slot + ".named[\"brick\"].material", BlockHandle());
  expect("single=- brick=- white tiles=Blue", 3, __LINE__);
  checkOk(b.history.undo(b.ctx), "undoing the empty write");
  expect("single=- brick=Red white tiles=Blue", 4, __LINE__);
  write(slot + ".material", blue);
  expect("single=Blue brick=Red white tiles=Blue", 4, __LINE__);
  checkOk(assign(b, object, blue, "brick"), "assigning");
  expect("single=Blue brick=Blue white tiles=Blue", 5, __LINE__);
  checkOk(assign(b, object, BlockHandle(), "brick"), "removing");
  expect("single=Blue white tiles=Blue", 6, __LINE__);
  checkOk(b.history.undo(b.ctx), "undoing the removal");
  expect("single=Blue brick=Blue white tiles=Blue", 7, __LINE__);
}

/* ---- files ---- */

std::unique_ptr<Bare> again(Bare &b, const char *what)
{
  const litestl::util::Vector<uint8_t> bytes = saved(b);
  return loaded(std::span<const uint8_t>(bytes.data(), size_t(bytes.size())), what);
}

void testV1()
{
  std::vector<uint8_t> bytes;
  if (!readFile(FORGEDCC_TEST_DATA "/renderkit_slots_v1.coredcc", &bytes)) {
    printf("FAILED: renderkit_slots_v1.coredcc doesn't open\n");
    failures++;
    return;
  }
  auto expect = [](Bare &b) {
    auto object = [&](const char *name) { return b.named(kObjectType, name); };
    auto light = [&](const char *name) { return b.named(renderkit::kLightType, name); };
    SLOT(b, object("Own"), "single=Red");
    SLOT(b, light("Own"), "single=Blue");
    SLOT(b, object("Shared"), "no slot");
    SLOT(b, light("Shared"), "single=Blue");
    SLOT(b, object("Emptied"), "single=-");
    SLOT(b, light("Emptied"), "no slot");
    SLOT(b, object("Plain"), "no slot");
    /* A name that nothing is called gets what the object was drawn with. */
    const BlockHandle none;
    checkText(foundText(b, object("Own"), light("Own"), "brick"), "Red Object", "Own", __LINE__);
    checkText(foundText(b, object("Shared"), light("Shared"), "brick"), "Blue Data", "Shared", __LINE__);
    checkText(foundText(b, object("Emptied"), light("Emptied"), ""), "- None", "Emptied", __LINE__);
    checkText(foundText(b, object("Plain"), none, ""), "- None", "Plain", __LINE__);
    checkOk(b.lib.auditRelations(), "the relations");
  };
  std::unique_ptr<Bare> first = loaded(std::span<const uint8_t>(bytes.data(), bytes.size()), "version 1");
  if (first == nullptr) {
    return;
  }
  expect(*first);
  std::unique_ptr<Bare> second = again(*first, "version 1 saved again");
  if (second == nullptr) {
    return;
  }
  expect(*second);
  const BlockHandle own = second->named(kObjectType, "Own");
  checkOk(assign(*second, own, second->named(renderkit::kMaterialType, "Blue"), "brick"), "a name on an old slot");
  SLOT(*second, own, "single=Red brick=Blue");
}

void testSave()
{
  Bare b;
  newLight(b, "Lamp");
  newLight(b, "Other");
  const BlockHandle object = b.named(kObjectType, "Lamp"), data = b.named(renderkit::kLightType, "Lamp");
  const BlockHandle red = newMaterial(b, "Red"), blue = newMaterial(b, "Blue"), gone = newMaterial(b, "Gone");
  checkOk(assign(b, object, red), "single");
  checkOk(assign(b, object, blue, "roof"), "roof");
  checkOk(assign(b, object, red, "brick"), "brick");
  checkOk(assign(b, object, gone, "glass"), "glass");
  checkOk(assign(b, data, blue, "brick"), "the data's brick");
  checkOk(b.run(kDeleteBlockCommand, {{"block", gone}}), "deleting Gone");
  const char *const want = "single=Red brick=Red glass=- roof=Blue";
  SLOT(b, object, want);

  const litestl::util::Vector<uint8_t> bytes = saved(b);
  std::unique_ptr<Bare> first = loaded(std::span<const uint8_t>(bytes.data(), size_t(bytes.size())), "saved");
  if (first == nullptr) {
    return;
  }
  SLOT(*first, first->named(kObjectType, "Lamp"), want);
  SLOT(*first, first->named(renderkit::kLightType, "Lamp"), "single=- brick=Blue");
  SLOT(*first, first->named(kObjectType, "Other"), "no slot");
  checkOk(first->lib.auditRelations(), "the relations of the loaded file");
  /* Saved again, the file is the same. */
  const litestl::util::Vector<uint8_t> twice = saved(*first);
  std::unique_ptr<Bare> second = loaded(std::span<const uint8_t>(twice.data(), size_t(twice.size())), "saved twice");
  if (second == nullptr) {
    return;
  }
  const litestl::util::Vector<uint8_t> thrice = saved(*second);
  CHECK(twice.size() == thrice.size() && memcmp(twice.data(), thrice.data(), size_t(twice.size())) == 0);
}

/* The slot is damaged in memory, where nothing checks it, and saved: the file then has the damage. */
void testDamaged()
{
  struct Damage {
    const char *what, *first, *second;
    bool refused;
  };
  for (const Damage &d : {Damage{"whole", "brick", "roof", false},
                          Damage{"an empty name", "", "roof", true},
                          Damage{"a name twice", "roof", "roof", true},
                          Damage{"names out of order", "zinc", "roof", true}})
  {
    Bare b;
    newLight(b, "Lamp");
    const BlockHandle object = b.named(kObjectType, "Lamp"), red = newMaterial(b, "Red");
    checkOk(assign(b, object, red, "brick"), "brick");
    checkOk(assign(b, object, red, "roof"), "roof");
    auto *slot = static_cast<MaterialSlot *>(b.lib.attachment(object, TypeId::of(renderkit::kMaterialSlotType)));
    slot->named[0].name = d.first;
    slot->named[1].name = d.second;
    const litestl::util::Vector<uint8_t> bytes = saved(b);

    Bare in(false);
    Result<LoadReport> r = loadLibrary(in.ctx, std::span<const uint8_t>(bytes.data(), size_t(bytes.size())));
    if (!checkOk(r.status(), d.what)) {
      continue;
    }
    const BlockHandle lamp = in.named(kObjectType, "Lamp");
    int unread = 0;
    in.lib.forEachOpaqueAttachment(lamp, [&](const OpaqueAttachment &) { unread++; });
    printf("%s: %lld issues, %s\n",
           d.what,
           (long long)r->issues.total,
           r->issues.first.size() > 0 ? r->issues.first[0].why.message() : "");
    CHECK(r->issues.total == (d.refused ? 1 : 0) && unread == (d.refused ? 1 : 0));
    SLOT(in, lamp, d.refused ? "no slot" : "single=- brick=Red roof=Red");
    checkOk(in.lib.auditRelations(), "the relations");
  }
}

/* ---- copies ---- */

void testCopies()
{
  Bare b;
  newLight(b, "Lamp");
  const BlockHandle object = b.named(kObjectType, "Lamp"), data = b.named(renderkit::kLightType, "Lamp");
  const BlockHandle red = newMaterial(b, "Red"), blue = newMaterial(b, "Blue");
  newMaterial(b, "tile");
  checkOk(assign(b, object, red, "brick"), "brick");
  checkOk(assign(b, data, blue, "roof"), "roof");
  FOUND("tile", "tile Name");

  auto duplicate = [&](BlockHandle h) {
    const std::string ref = formatRef(b.rt, coredcc::detail::pointerTo(b.lib, h).asPointer());
    const BlockHandle made = [&]() {
      std::vector<BlockHandle> before;
      b.lib.forEach([&](BlockHandle x, const Datablock &) { before.push_back(x); });
      checkOk(invoke(b.ctx, "core.block.duplicate(block=\"" + ref + "\")").status(), "duplicating");
      BlockHandle found;
      b.lib.forEach([&](BlockHandle x, const Datablock &d) {
        bool old = false;
        for (BlockHandle y : before) {
          old = old || y == x;
        }
        if (!old && d.type() == b.lib.get(h)->type()) {
          found = x;
        }
      });
      return found;
    }();
    CHECK(bool(made));
    checkOk(b.lib.auditRelations(), "the relations after a duplicate");
    return made;
  };

  /* A copy has the slot, and an edit of it leaves the original's alone. */
  const BlockHandle copy = duplicate(object);
  SLOT(b, copy, "single=- brick=Red");
  checkOk(assign(b, copy, blue, "brick"), "Blue on the copy");
  checkOk(assign(b, copy, blue, "glass"), "another name on the copy");
  SLOT(b, copy, "single=- brick=Blue glass=Blue");
  SLOT(b, object, "single=- brick=Red");
  const BlockHandle dataCopy = duplicate(data);
  checkOk(assign(b, dataCopy, BlockHandle(), "roof"), "removing the copy's pair");
  SLOT(b, dataCopy, "single=-");
  SLOT(b, data, "single=- roof=Blue");

  /* A material's copy keeps its name: neither is taken by it now. A pair keeps the one it had. */
  const BlockHandle tileCopy = duplicate(b.named(renderkit::kMaterialType, "tile"));
  FOUND("tile", "- None several");
  checkOk(b.run(kDeleteBlockCommand, {{"block", tileCopy}}), "deleting the copy");
  FOUND("tile", "tile Name");
  duplicate(red);
  SLOT(b, object, "single=- brick=Red");
  FOUND("brick", "Red ObjectPair");
  CHECK(renderkit::materialForName(b.lib, object, data, "brick", MaterialsByName(b.lib)).material == red);

  /* The object deleted and brought back, with its data. */
  checkOk(b.run(kDeleteBlockCommand, {{"block", object}}), "deleting the object");
  checkOk(b.lib.auditRelations(), "the relations after the delete");
  checkText(foundText(b, BlockHandle(), data, "roof"), "Blue DataPair", "the data without its object", __LINE__);
  checkOk(b.history.undo(b.ctx), "undoing the delete");
  SLOT(b, object, "single=- brick=Red");
  checkOk(b.run(kDeleteBlockCommand, {{"block", data}}), "deleting the data");
  checkOk(b.history.undo(b.ctx), "undoing the data's delete");
  SLOT(b, data, "single=- roof=Blue");
  FOUND("roof", "Blue DataPair");
  checkOk(b.lib.auditRelations(), "the relations after the undos");
}

struct Case {
  const char *name;
  void (*run)();
};
const Case kCases[] = {{"rule", testRule},
                       {"missing", testMissing},
                       {"assign", testAssign},
                       {"remembered", testRemembered},
                       {"path", testPath},
                       {"v1", testV1},
                       {"save", testSave},
                       {"damaged", testDamaged},
                       {"copies", testCopies}};

} // namespace

int main(int argc, char **argv)
{
  if (argc > 2 && strcmp(argv[1], "write_slots") == 0) {
    return writeSlots(argv[2]);
  }
  for (const Case &c : kCases) {
    if (argc == 2 && strcmp(argv[1], c.name) == 0) {
      c.run();
      printf("%s\n", failures == 0 ? "passed" : "failed");
      return failures == 0 ? 0 : 1;
    }
  }
  printf("usage: forgedcc_material_names_tests ");
  for (const Case &c : kCases) {
    printf("%s|", c.name);
  }
  printf("write_slots <file>\n");
  return 1;
}
