#include "zc/scripting/script_object.h"

#include "base/general.h"
#include "base/zc_array.h"
#include "user_object.h"
#include "zc/ffscript.h"
#include "zc/scripting/types/bitmap.h"
#include "zc/scripting/types/genericdata.h"
#include "zc/scripting/types/user_object.h"
#include "zc/scripting/zasm_check.h"
#include "zc/zscriptversion.h"

#include <ranges>
#include <unordered_map>
#include <unordered_set>
#include <utility>

// TODO: make these static.
std::map<uint32_t, std::unique_ptr<script_object_base>> script_objects;

std::map<script_object_type, std::vector<uint32_t>> script_object_ids_by_type;
std::vector<uint32_t> script_object_autorelease_pool;
std::vector<uint32_t> next_script_object_id_freelist;
std::vector<uint32_t> untyped_internal_arrays_retaining_references;

// O(1) membership index for script_object_autorelease_pool. The index is the
// source of truth: removal only erases from the index, leaving a stale entry
// behind in the vector (an eager vector erase would make each removal
// O(pool size), so N removals cost O(N^2)). Stale entries are filtered out
// when the pool is drained.
static std::unordered_set<uint32_t> script_object_autorelease_pool_index;

// Each id's position within its type's vector in script_object_ids_by_type,
// so removal is O(1) via swap-and-pop (a linear scan would make deleting N
// objects cost O(N^2)). As a result the per-type vectors are not kept in
// insertion order.
static std::unordered_map<uint32_t, size_t> script_object_ids_by_type_locator;

void clear_script_object_ids_by_type()
{
	script_object_ids_by_type.clear();
	script_object_ids_by_type_locator.clear();
}

void script_object_autorelease_pool_add(uint32_t id)
{
	if (script_object_autorelease_pool_index.insert(id).second)
		script_object_autorelease_pool.push_back(id);
}

bool script_object_autorelease_pool_remove(uint32_t id)
{
	return script_object_autorelease_pool_index.erase(id);
}

bool script_object_autorelease_pool_contains(uint32_t id)
{
	return script_object_autorelease_pool_index.contains(id);
}

bool script_object_autorelease_pool_empty()
{
	return script_object_autorelease_pool_index.empty();
}

std::vector<uint32_t> script_object_autorelease_pool_take()
{
	// An id removed and later re-added appears twice in the vector; keep the
	// last occurrence so it drains from its most recent position.
	std::vector<uint32_t> ids;
	ids.reserve(script_object_autorelease_pool_index.size());
	for (auto it = script_object_autorelease_pool.rbegin(); it != script_object_autorelease_pool.rend(); it++)
	{
		if (script_object_autorelease_pool_index.erase(*it))
			ids.push_back(*it);
	}
	std::reverse(ids.begin(), ids.end());
	script_object_autorelease_pool.clear();
	return ids;
}

static int allocations_since_last_gc;
static int deallocations_since_last_gc;

// Objects whose ZScript destructor is currently executing. They (and their
// destructors' local stacks, see active_object_dtor_script_datas) are GC roots,
// and must never be deleted re-entrantly.
static std::vector<uint32_t> objects_being_destructed;

// While run_gc iterates its unreachable-id lists, ids freed along the way (by
// destructors releasing references) must not be handed out to new allocations:
// a reused id would make those lists point at fresh, live objects. Freed ids
// are parked here until the GC finishes.
static bool gc_in_progress;
static std::vector<uint32_t> ids_freed_during_gc;

// While an object being deleted releases the objects it holds, the ones that reach a reference
// count of 0 are added here instead of being deleted right away (see delete_script_object).
static std::vector<uint32_t>* deferred_deletes;

// Objects that have released the objects they hold, but are still to be erased (they wait for those
// to be deleted first; see delete_script_object).
static std::vector<uint32_t> objects_being_deleted;

// References that the engine itself holds for now, which are GC roots: those still to be released by
// each script_object_ref_dec_all in progress (the next one is last), and pinned objects.
static std::vector<uint32_t> engine_held_refs;

// The engine storage slots holding objects (see engine_object_slot_set).
static std::map<engine_object_slot, script_object_type> engine_object_slots;

// The value in a slot, or nullptr if the slot doesn't exist (ex. a saved slot that the
// storage, as loaded, is too small for).
static const int32_t* engine_object_slot_ptr(engine_object_slot slot)
{
	auto element = [&](const auto& container) -> const int32_t* {
		return slot.index < container.size() ? &container[slot.index] : nullptr;
	};

	switch (slot.storage)
	{
		case engine_object_storage::screen_d:
		{
			const auto& storage = std::as_const(game->screen_d);
			return slot.key < storage.size() ? element(storage[slot.key]) : nullptr;
		}
		case engine_object_storage::screen_data:
		{
			const auto& storage = std::as_const(game->screen_data);
			return slot.key < storage.size() ? element(storage[slot.key]) : nullptr;
		}
		case engine_object_storage::generic_data:
			if (slot.key < 1 || slot.key >= NUMSCRIPTSGENERIC)
				return nullptr;
			return element(std::as_const(user_genscript::get(slot.key).data));
	}
	return nullptr;
}

// Like engine_object_slot_ptr, for writing.
static int32_t* engine_object_slot_mut_ptr(engine_object_slot slot)
{
	if (!engine_object_slot_ptr(slot))
		return nullptr;

	switch (slot.storage)
	{
		case engine_object_storage::screen_d:
			return &game->screen_d[slot.key][slot.index];
		case engine_object_storage::screen_data:
			return &game->screen_data[slot.key][slot.index];
		case engine_object_storage::generic_data:
			return &user_genscript::get(slot.key).data[slot.index];
	}
	return nullptr;
}

static int32_t engine_object_slot_get(engine_object_slot slot)
{
	const int32_t* value = engine_object_slot_ptr(slot);
	return value ? *value : 0;
}

// Restores the slots holding objects (from the save file), retaining their objects.
static void restore_engine_object_slots(const std::vector<std::pair<engine_object_slot, script_object_type>>& slots)
{
	for (auto [slot, type] : slots)
	{
		int32_t* value = engine_object_slot_mut_ptr(slot);
		if (!value)
			continue;

		int32_t id = *value;
		if (can_restore_object_type(type) && script_objects.contains(id) && script_objects[id]->type == type)
		{
			engine_object_slots[slot] = type;
			script_object_ref_inc(id);
		}
		else *value = 0;
	}
}

static bool is_reserved_bitmap_id(uint32_t id)
{
	// Used by internal bitmaps (see do_loadbitmapid).
	if (id >= 9 && id <= 16)
		return true;

	return false;
}

// Returns true if an id is not usable for an object id.
static bool is_reserved_object_id(uint32_t id)
{
	if (is_reserved_bitmap_id(id))
		return true;

	// RT_SCREEN, RT_BITMAP0, etc. can be given the draw commands. We must be able to
	// distinguish those from user bitmaps, so make this range unusable.
	if (id < 60000 || id == -10000 || id == -20000)
		return true;

	// These are often used to indicate "no value" (such as accessing an invalid array or out of
	// bounds).
	if (id == -10000 || id == -1)
		return true;

	return false;
}

static uint32_t get_next_script_object_id()
{
	const uint32_t ID_FREELIST_FILL_AMOUNT = 1000;
	// Don't start at 1 because is_reserved_object_id excludes all low values.
	const uint32_t MIN_ID = 60000;

	if (next_script_object_id_freelist.empty())
	{
		// Remember where we left off.
		static uint32_t id = MIN_ID;
		uint32_t items_checked = 0;

		while (next_script_object_id_freelist.size() < ID_FREELIST_FILL_AMOUNT)
		{
			if (!script_objects.contains(id) && !is_reserved_object_id(id) &&
			    !(gc_in_progress && util::contains(ids_freed_during_gc, id)))
				next_script_object_id_freelist.push_back(id);

			id++;
			items_checked++;

			if (unlikely(id == (uint32_t)-1))
				id = MIN_ID;

			// Prevent an infinite loop if memory is truly full.
			if (unlikely(items_checked > (uint32_t)-1))
				break;
		}
	}

	// ~4 billion objects is a lot, so it's unlikely this condition will ever be true.
	// But just in case...
	if (next_script_object_id_freelist.empty())
		Z_error_fatal("Ran out of storage for script objects\n");

	auto ret_id = next_script_object_id_freelist.back();
	next_script_object_id_freelist.pop_back();
	return ret_id;
}

void init_script_objects()
{
	next_script_object_id_freelist.clear();
	// See `is_reserved_object_id` for why ids do not begin at 1.
	for (uint32_t id = 61000; id >= 60001; id--)
		next_script_object_id_freelist.push_back(id);
	script_objects.clear();
	script_array_cache_clear();
	script_object_lookup_cache_clear();
	clear_script_object_ids_by_type();
	script_object_autorelease_pool.clear();
	script_object_autorelease_pool_index.clear();
	objects_being_destructed.clear();
	gc_in_progress = false;
	ids_freed_during_gc.clear();
	deferred_deletes = nullptr;
	objects_being_deleted.clear();
	engine_held_refs.clear();
	engine_object_slots.clear();
	allocations_since_last_gc = 0;
	deallocations_since_last_gc = 0;

	game->load_objects(ZScriptVersion::gc_arrays());

	if (!ZScriptVersion::gc())
		return;

	// Set reference counts.

	for (size_t i = 0; i < MAX_GLOBAL_VARIABLES; i++)
	{
		auto type = game->global_d_types[i];
		if (can_restore_object_type(type) && script_objects.contains(game->global_d[i]))
			script_object_ref_inc(game->global_d[i]);
		else if (type != script_object_type::none)
			game->global_d[i] = 0;
	}

	for (auto& [id, object] : script_objects)
		object->restore_references();

	if (ZScriptVersion::gc_arrays())
		restore_engine_object_slots(game->engine_object_slots);

	if (!ZScriptVersion::gc_arrays())
	{
		for (auto& aptr : game->globalRAM)
		{
			if (!aptr.HoldsObjects())
				continue;
	
			if (!can_restore_object_type(aptr.ObjectType()))
			{
				for (int i = 0; i < aptr.Size(); i++)
					aptr[i] = 0;
				continue;
			}
	
			for (int i = 0; i < aptr.Size(); i++)
			{
				if (script_objects.contains(aptr[i]))
					script_object_ref_inc(aptr[i]);
				else
					aptr[i] = 0;
			}
		}
		// This covers any arrays held by saved objects.
		for (auto& aptr : objectRAM | std::views::values)
		{
			if (!aptr.HoldsObjects())
				continue;
	
			if (!can_restore_object_type(aptr.ObjectType()))
			{
				for (int i = 0; i < aptr.Size(); i++)
					aptr[i] = 0;
				continue;
			}
	
			for (int i = 0; i < aptr.Size(); i++)
			{
				if (script_objects.contains(aptr[i]))
					script_object_ref_inc(aptr[i]);
				else
					aptr[i] = 0;
			}
		}
	}
}

bool can_register_existing_script_object_id(uint32_t id)
{
	// Saves made before 3.0 have ids that are reserved now, so only reject ids in use.
	return !script_objects.contains(id);
}

void register_script_object(script_object_base* object, script_object_type type, uint32_t id)
{
	if (id == -1)
		id = get_next_script_object_id();

	object->type = type;
	object->id = id;
	script_objects[id] = std::unique_ptr<script_object_base>(object);
	// Overwrite rather than invalidate: if this id was already present, the old
	// object was just destroyed by the assignment above.
	script_object_lookup_cache[id & (SCRIPT_OBJECT_CACHE_SIZE - 1)] = object;
	auto& type_ids = script_object_ids_by_type[type];
	script_object_ids_by_type_locator[id] = type_ids.size();
	type_ids.push_back(id);

	allocations_since_last_gc++;
	object->ref_count = 1;
	script_object_autorelease_pool_add(id);
}

static void script_object_ref_inc(script_object_base* object)
{
	object->ref_count++;

	// Remove the autorelease pool when an object gets its first explicit retaining reference.
	if (object->ref_count == 2 && script_object_autorelease_pool_remove(object->id))
		script_object_ref_dec(object->id);
}

void script_object_ref_inc(uint32_t id)
{
	if (!id)
		return;

	auto object = get_script_object_checked(id);
	if (object)
		script_object_ref_inc(object);
}

static void script_object_ref_dec(script_object_base* object)
{
	DCHECK(ZScriptVersion::gc());

	if (object->ref_count <= 0)
	{
		scripting_log_error_with_context("Invalid object reference decrement in script_object_ref_dec: {}", object->id);
		// ZASM can mark any value as an object reference (MARK_TYPE_STACK, REF_DEC, ...), which
		// releases references that were never taken.
		ZASM_DCHECK_CONTINUE(object->ref_count > 0);
		return;
	}

	object->ref_count--;

	if (object->global)
		return;

	if (ZScriptVersion::gc() && object->ref_count == 0)
	{
		if (deferred_deletes)
			deferred_deletes->push_back(object->id);
		else
			delete_script_object(object->id);
	}
}

void script_object_pin(script_object_base* object)
{
	object->ref_count++;
	engine_held_refs.push_back(object->id);
}

void script_object_unpin(script_object_base* object)
{
	// Usually the last one, but two pins in the same scope can be undone in any order.
	auto it = std::find(engine_held_refs.rbegin(), engine_held_refs.rend(), object->id);
	DCHECK(it != engine_held_refs.rend());
	engine_held_refs.erase(std::next(it).base());
	script_object_ref_dec(object);
}

void script_object_ref_dec(uint32_t id)
{
	if (!id)
		return;

	auto object = get_script_object_checked(id);
	if (object)
		script_object_ref_dec(object);
}

void script_object_assign(int32_t& slot, int32_t id)
{
	uint32_t previous = slot;
	script_object_ref_inc(id);
	slot = id;
	script_object_ref_dec(previous);
}

void script_object_ref_dec_all(const std::vector<uint32_t>& ids)
{
	size_t base = engine_held_refs.size();
	engine_held_refs.insert(engine_held_refs.end(), ids.rbegin(), ids.rend());
	while (engine_held_refs.size() > base)
	{
		uint32_t id = engine_held_refs.back();
		engine_held_refs.pop_back();
		script_object_ref_dec(id);
	}
}

// Transfers a counted reference into the autorelease pool: the object stays alive
// (with no net reference count change) until the pool next drains. If the object is
// already in the pool, the reference is released outright. Use this when removing
// the last reference to an object that is about to be returned to a script.
void script_object_transfer_ref_to_autorelease_pool(uint32_t id)
{
	if (!id)
		return;

	if (!script_object_autorelease_pool_contains(id))
		script_object_autorelease_pool_add(id);
	else
		script_object_ref_dec(id);
}

script_object_base* script_object_lookup_cache[SCRIPT_OBJECT_CACHE_SIZE];

void script_object_lookup_cache_clear()
{
	for (auto& entry : script_object_lookup_cache)
		entry = nullptr;
}

script_object_base* get_script_object(uint32_t id)
{
	script_object_base* cached = script_object_lookup_cache[id & (SCRIPT_OBJECT_CACHE_SIZE - 1)];
	if (cached && cached->id == id)
		return cached;

	auto it = script_objects.find(id);
	if (it != script_objects.end())
	{
		script_object_lookup_cache[id & (SCRIPT_OBJECT_CACHE_SIZE - 1)] = it->second.get();
		return it->second.get();
	}
	return nullptr;
}

script_object_base* get_script_object_checked(uint32_t id)
{
	if (is_reserved_bitmap_id(id))
		return nullptr;

	auto object = get_script_object(id);
	if (!object)
		scripting_log_error_with_context("Invalid object pointer used in get_script_object_checked: {}", id);
	return object;
}

const std::map<uint32_t, std::unique_ptr<script_object_base>>& get_script_objects()
{
	return script_objects;
}

// Runs the object's ZScript destructor, at most once ever. The object is kept
// alive (and guarded against re-entrant deletion) while it runs.
static bool run_destructor(script_object_base* object)
{
	auto usr_object = dynamic_cast<user_object*>(object);
	if (!usr_object || !usr_object->destruct.pc)
		return false;

	// Bump the reference count so temporary references created while the
	// destructor runs can't hit 0 and delete the object re-entrantly.
	object->ref_count++;
	// Clear the destructor before running it, so that no re-entrant path can
	// ever run it a second time.
	auto exec = usr_object->destruct;
	usr_object->destruct.pc = 0;
	objects_being_destructed.push_back(object->id);
	exec.execute();
	objects_being_destructed.pop_back();
	object->ref_count--;
	return true;
}

// The first half of deleting an object: runs its destructor and releases the objects it holds.
// Those that are now unreferenced are added to `released`, to be deleted before the object itself
// is (in finish_delete_script_object). Returns false if the object is not to be deleted after all.
static bool begin_delete_script_object(uint32_t id, bool remove_refs, std::vector<uint32_t>& released)
{
	auto it = script_objects.find(id);
	if (it == script_objects.end())
		return false;

	script_object_base* object = it->second.get();

	// Bitmap objects can't be deleted right away, since drawing operations are deferred slightly.
	// We must wait for the script drawing to be done with it, which is signaled by script_bitmaps::update
	if (object->type == script_object_type::bitmap)
	{
		auto bitmap = static_cast<user_bitmap*>(object);
		if (!bitmap->can_del())
		{
			bitmap->free_obj();
			return false;
		}
	}

	// An object whose destructor is currently running must not be deleted out
	// from under it (for example, by a GC run triggered within the destructor).
	if (util::contains(objects_being_destructed, id) || util::contains(objects_being_deleted, id))
		return false;

	// Deleting because the last reference was released (rather than, say, the
	// engine resetting all objects).
	bool unreferenced = object->ref_count == 0;

	// Artificially bump the reference count to prevent re-entrant deletion.
	// When the ZScript destructor runs, temporary engine stack references
	// will increment/decrement this safely without hitting 0 again.
	object->ref_count++;

	// A destructor can store `this` somewhere (ex. a global variable), resurrecting
	// the object. It must stay alive then - deleting it would leave that reference
	// dangling, and its id would soon be reused by an unrelated object. The
	// destructor never runs again, so the object is deleted normally the next time
	// its reference count reaches zero.
	if (run_destructor(object) && unreferenced && object->ref_count > 1)
	{
		object->ref_count--;
		return false;
	}

	objects_being_deleted.push_back(id);

	if (remove_refs)
	{
		std::vector<uint32_t> retained_ids;
		object->get_retained_ids(retained_ids);
		auto outer_deferred_deletes = deferred_deletes;
		deferred_deletes = &released;
		for (auto id : retained_ids)
			script_object_ref_dec(id);
		deferred_deletes = outer_deferred_deletes;
	}

	if (!ZScriptVersion::gc_arrays())
	{
		if (auto usr_object = dynamic_cast<user_object*>(object))
		{
			for (int ind = usr_object->owned_vars; ind < usr_object->data.size(); ++ind)
			{
				auto arrptr = usr_object->data.at(ind)/10000;
				auto it = objectRAM.find(-arrptr);
				if (it != objectRAM.end())
					objectRAM.erase(it);
			}
		}
	}

	// Restore the reference count (doesn't really matter, about to delete it).
	object->ref_count--;
	return true;
}

static void finish_delete_script_object(uint32_t id, script_object_base* object)
{
	if (auto it = std::find(objects_being_deleted.rbegin(), objects_being_deleted.rend(), id); it != objects_being_deleted.rend())
		objects_being_deleted.erase(std::next(it).base());

	// Nothing should delete an object in objects_being_deleted (GC runs treat them as roots), but
	// destructors have run since begin_delete_script_object, so be sure the id still maps to it.
	auto it = script_objects.find(id);
	if (it == script_objects.end() || it->second.get() != object)
		return;

	if (auto locator_it = script_object_ids_by_type_locator.find(id); locator_it != script_object_ids_by_type_locator.end())
	{
		auto& type_ids = script_object_ids_by_type[object->type];
		size_t index = locator_it->second;
		DCHECK(index < type_ids.size() && type_ids[index] == id);
		type_ids[index] = type_ids.back();
		type_ids.pop_back();
		if (index < type_ids.size())
			script_object_ids_by_type_locator[type_ids[index]] = index;
		script_object_ids_by_type_locator.erase(id);
	}
	script_array_cache_invalidate(id);
	if (auto& slot = script_object_lookup_cache[id & (SCRIPT_OBJECT_CACHE_SIZE - 1)]; slot == object)
		slot = nullptr;
	script_objects.erase(it);
	deallocations_since_last_gc++;

	if (gc_in_progress)
		ids_freed_during_gc.push_back(id);
	else if (next_script_object_id_freelist.size() < 10000)
		next_script_object_id_freelist.push_back(id);
}

void delete_script_object(uint32_t id, bool remove_refs)
{
	// Deleting an object can make the objects it holds unreferenced, and so deleted too. That is
	// done with a stack here rather than recursion, which a long chain of objects (ex. a linked
	// list) would take past the native stack's end. The order is the same as recursion would give:
	// an object's destructor runs, then each object it released is deleted (with everything that
	// one released), and then the object itself is.
	struct pending_delete
	{
		uint32_t id;
		script_object_base* object;
		std::vector<uint32_t> released;
		size_t next_released = 0;
	};
	std::vector<pending_delete> stack;

	// A destructor releasing an object deletes it right away, as outside of any deletion.
	auto outer_deferred_deletes = deferred_deletes;
	deferred_deletes = nullptr;

	stack.push_back({id, get_script_object(id)});
	if (!begin_delete_script_object(id, remove_refs, stack.back().released))
		stack.pop_back();
	while (!stack.empty())
	{
		auto& top = stack.back();
		if (top.next_released == top.released.size())
		{
			finish_delete_script_object(top.id, top.object);
			stack.pop_back();
			continue;
		}

		uint32_t released_id = top.released[top.next_released++];
		// Something since (ex. a destructor) may have referenced it again, or deleted it.
		auto object = get_script_object(released_id);
		if (!object || object->ref_count != 0)
			continue;

		pending_delete next = {released_id, object};
		if (begin_delete_script_object(released_id, true, next.released))
			stack.push_back(std::move(next));
	}

	deferred_deletes = outer_deferred_deletes;
}

void own_script_object(script_object_base* object, ScriptType type, int i)
{
	if (!ZScriptVersion::gc())
	{
		object->set_owned_by_script(type, i);
		return;
	}

	// A destructor runs as the script that made the object, which may have ended since. Nothing
	// would ever release what that script owns.
	if (!active_object_dtor_script_datas.empty() && !is_script_running(type, i))
		type = ScriptType::None;

	bool was_owned = object->is_owned();
	object->set_owned_by_script(type, i);
	bool is_owned = type != ScriptType::None;
	if (was_owned && !is_owned)
		script_object_ref_dec(object);
	else if (!was_owned && is_owned)
		script_object_ref_inc(object);
}

void own_script_object(script_object_base* object, sprite* sprite)
{
	if (!sprite)
		return;

	if (!ZScriptVersion::gc())
	{
		object->set_owned_by_sprite(sprite);
		return;
	}

	bool was_owned = object->is_owned();
	object->set_owned_by_sprite(sprite);
	bool is_owned = sprite;
	if (was_owned && !is_owned)
		script_object_ref_dec(object);
	else if (!was_owned && is_owned)
		script_object_ref_inc(object);
}

void free_script_object(uint32_t id)
{
	if (!ZScriptVersion::gc())
		delete_script_object(id);
}

// Returns set of object ids that are reachable from root objects.
static auto run_mark_and_sweep(bool only_include_global_roots)
{
	std::set<uint32_t> live_object_ids;

	std::vector<script_object_base*> all_objects;
	std::vector<script_array*> script_arrays;
	for (auto& [id, object] : script_objects)
	{
		all_objects.push_back(object.get());

		if (object->type == script_object_type::array)
		{
			auto array = static_cast<script_array*>(object.get());
			script_arrays.push_back(array);
		}
	}

	for (auto& object : all_objects)
	{
		// Something owned by a script or sprite (see own_script_object) lives until its owner is
		// done, even if nothing else refers to it.
		if (object->global || (!only_include_global_roots && object->is_owned()))
			live_object_ids.insert(object->id);
	}
	if (!ZScriptVersion::gc_arrays())
	{
		for (auto& aptr : game->globalRAM)
		{
			if (aptr.HoldsObjects())
			{
				for (int i = 0; i < aptr.Size(); i++)
				{
					live_object_ids.insert(aptr[i]);
				}
			}
			// Not checking "MaybeHoldsObjects" because globalRAM is only used in older quests.
		}
	}
	for (size_t i = 0; i < MAX_GLOBAL_VARIABLES; i++)
	{
		if (game->global_d_types[i] != script_object_type::none)
			live_object_ids.insert(game->global_d[i]);
	}
	for (auto& slot : engine_object_slots | std::views::keys)
		live_object_ids.insert(engine_object_slot_get(slot));
	if (!only_include_global_roots)
	{
		if (!ZScriptVersion::gc_arrays())
		{
			for (auto& aptr : localRAM)
			{
				if (aptr.HoldsObjects())
				{
					for (int i = 0; i < aptr.Size(); i++)
					{
						live_object_ids.insert(aptr[i]);
					}
				}
				// Not checking "MaybeHoldsObjects" because localRAM is only used in older quests.
			}
		}
		for (auto array : script_arrays)
		{
			if (array->internal_id && !array->internal_expired)
				live_object_ids.insert(array->id);
		}
		for (auto& data : scriptEngineDatas | std::views::values)
			for_each_script_object_ref(data, [&](uint32_t id) { live_object_ids.insert(id); });
		// The index, not the vector - the vector can contain stale entries.
		for (auto id : script_object_autorelease_pool_index)
			live_object_ids.insert(id);
		// Objects currently running their destructor, and the local stacks of those
		// destructors, are roots too - otherwise a GC triggered from within a
		// destructor could delete objects the destructor is still using.
		for (auto id : objects_being_destructed)
			live_object_ids.insert(id);
		// Objects partway through being deleted have already released what they hold. If a GC run
		// (from the destructor of an object they released) found them unreachable, it would
		// release those references again.
		for (auto id : objects_being_deleted)
			live_object_ids.insert(id);
		for (auto id : engine_held_refs)
		{
			// Hand-written ZASM can hold a number that isn't an object.
			if (get_script_object(id))
				live_object_ids.insert(id);
		}
		for (auto* named_data : active_object_dtor_script_datas)
			for_each_script_object_ref(*named_data->data, [&](uint32_t id) { live_object_ids.insert(id); });
	}

	// Insert all root objects into worklist.
	std::set<script_object_base*> worklist;
	for (auto& id : live_object_ids)
	{
		if (is_reserved_object_id(id))
			continue;

		auto object = get_script_object(id);
		// Only hand-written ZASM stores a number that isn't an object in something typed as one.
#ifdef ZC_FUZZ
		if (id && !object)
			fuzz_mark_invalid_zasm();
#else
		assert(id == 0 || object);
#endif
		if (!object)
			continue;

		worklist.insert(object);
	}

	std::vector<uint32_t> retained_ids;

	// Find all the reachable objects.
	while (worklist.size())
	{
		auto base_object = *worklist.begin();
		worklist.erase(worklist.begin());

		retained_ids.clear();
		base_object->get_retained_ids(retained_ids);
		for (auto id : retained_ids)
		{
			if (id && !live_object_ids.contains(id))
			{
				if (auto object = get_script_object(id))
				{
					live_object_ids.insert(id);
					worklist.insert(object);
				}
			}
		}
	}

	return std::make_pair(live_object_ids, all_objects);
}

std::set<uint32_t> find_script_objects_reachable_from_global_roots()
{
	auto [live_object_ids, _] = run_mark_and_sweep(true);
	return live_object_ids;
}

// Every registered slot must still hold a live object of its recorded type. If not, some
// write to the storage bypassed engine_object_slot_set & co.
static void check_engine_object_slots()
{
#ifdef DCHECK_IS_ON
	for (auto [slot, type] : engine_object_slots)
	{
		const int32_t* value = engine_object_slot_ptr(slot);
		DCHECK(value && *value);
		auto it = script_objects.find(*value);
		DCHECK(it != script_objects.end());
		DCHECK(it->second->type == type && it->second->ref_count > 0);
	}
#endif
}

// Find unreachable objects via mark-and-sweep, and destroy them.
// This handles cyclical objects.
// It should not be called very often as it can be expensive.
// Note: Most objects are cleared up via reference counting
// (when ref_count is zero in script_object_ref_dec).
void run_gc()
{
	check_engine_object_slots();

	// Park ids freed during the collection (a nested run_gc, triggered by an
	// allocating destructor, keeps the outer collection's parking in effect).
	bool was_gc_in_progress = gc_in_progress;
	gc_in_progress = true;

	auto [live_object_ids, all_objects] = run_mark_and_sweep(false);

	// Collect ids rather than using the object pointers directly: the destructors
	// below run script code that can delete other unreachable objects.
	std::vector<uint32_t> unreachable_ids;
	for (auto& object : all_objects)
	{
		if (!live_object_ids.contains(object->id))
			unreachable_ids.push_back(object->id);
	}

	// Run destructors first. They execute script code that can write to object
	// members, and those writes modify reference counts. That must settle before
	// the references retained by unreachable objects are released below, or a
	// destructor clearing a member would release the same reference twice -
	// possibly deleting a still-reachable object.
	bool any_destructor_ran = false;
	for (auto id : unreachable_ids)
	{
		auto object = get_script_object(id);
		if (!object)
			continue;

		if (run_destructor(object))
			any_destructor_ran = true;
	}

	if (any_destructor_ran)
	{
		// The destructors ran script code, which may have changed what is reachable
		// (or deleted some of these objects outright, allowing their ids to be
		// reused by new allocations). Recompute, and only delete what is still
		// unreachable.
		auto [live_object_ids2, _] = run_mark_and_sweep(false);
		std::erase_if(unreachable_ids, [&](uint32_t id) {
			return live_object_ids2.contains(id) || !script_objects.contains(id);
		});
	}

	// We're about to delete unreachable objects, but it's possible that they
	// retain objects that are reachable. It's important to release those
	// references now.
	for (auto id : unreachable_ids)
	{
		auto object = get_script_object(id);
		if (!object)
			continue;

		std::vector<uint32_t> retained_ids;
		object->get_retained_ids(retained_ids);
		for (auto retained_id : retained_ids)
		{
			// The child may be unreachable too, and thus will be deleted when the
			// loop below reaches it. So just update ref_count.
			auto child = get_script_object(retained_id);
			if (child) child->ref_count--;
		}
	}

	for (auto id : unreachable_ids)
	{
		bool remove_refs = false;
		delete_script_object(id, remove_refs);
	}

	gc_in_progress = was_gc_in_progress;
	if (!gc_in_progress)
	{
		for (auto id : ids_freed_during_gc)
		{
			if (next_script_object_id_freelist.size() < 10000)
				next_script_object_id_freelist.push_back(id);
		}
		ids_freed_during_gc.clear();
	}

	allocations_since_last_gc = 0;
	deallocations_since_last_gc = 0;
}

bool engine_object_slot_set(engine_object_slot slot, int32_t value, script_object_type type)
{
	int32_t* ptr = engine_object_slot_mut_ptr(slot);
	if (!ptr)
		return false;

	if (!ZScriptVersion::gc())
	{
		*ptr = value;
		return true;
	}

	auto it = engine_object_slots.find(slot);
	bool held_object = it != engine_object_slots.end();
	int32_t previous = *ptr;
	*ptr = value;

	bool is_object = type != script_object_type::none;
	if (is_object)
		engine_object_slots[slot] = type;
	else if (held_object)
		engine_object_slots.erase(it);

	// Increase, then decrease, to handle the case where a slot (holding the only
	// reference to an object) is assigned its own object. Release last, after the write,
	// so the write can't clobber an object the released object's destructor stores here.
	if (is_object)
		script_object_ref_inc(value);
	if (held_object)
		script_object_ref_dec(previous);
	return true;
}

// Forgets the slots in [first, last) and zeroes them in storage - so a script can't read
// back an id that is about to be released - returning their objects for the caller to
// release.
static std::vector<uint32_t> take_engine_object_slots(decltype(engine_object_slots)::iterator first, decltype(engine_object_slots)::iterator last)
{
	std::vector<uint32_t> ids;
	for (auto it = first; it != last; it++)
	{
		if (int32_t* value = engine_object_slot_mut_ptr(it->first))
		{
			ids.push_back(*value);
			*value = 0;
		}
	}
	engine_object_slots.erase(first, last);
	return ids;
}

void engine_object_storage_resize(engine_object_storage storage, uint32_t key, int32_t size)
{
	size = vbound(size, 0, 214748);
	auto ids = take_engine_object_slots(
		engine_object_slots.lower_bound({storage, key, (uint32_t)size}),
		engine_object_slots.lower_bound({storage, key + 1, 0}));
	// Resize before releasing, so a destructor can't store into the slots being removed.
	switch (storage)
	{
		case engine_object_storage::screen_d:
			NOTREACHED();
			break;
		case engine_object_storage::screen_data:
			game->scriptDataResize(key, size);
			break;
		case engine_object_storage::generic_data:
			user_genscript::get(key).dataResize(size);
			break;
	}
	script_object_ref_dec_all(ids);
}

void engine_object_storage_clear(engine_object_storage storage)
{
	auto ids = take_engine_object_slots(
		engine_object_slots.lower_bound({storage, 0, 0}),
		engine_object_slots.upper_bound({storage, UINT32_MAX, UINT32_MAX}));
	// Clear before releasing, so a destructor can't store into the storage being cleared.
	switch (storage)
	{
		case engine_object_storage::screen_d:
			game->screen_d.clear();
			break;
		case engine_object_storage::screen_data:
			game->screen_data.clear();
			break;
		case engine_object_storage::generic_data:
			for (int i = 1; i < NUMSCRIPTSGENERIC; i++)
				user_genscript::get(i).data.clear();
			break;
	}
	script_object_ref_dec_all(ids);
}

void engine_object_slots_reset()
{
	engine_object_slots.clear();
}

script_object_type engine_object_slot_type(engine_object_slot slot)
{
	auto it = engine_object_slots.find(slot);
	return it == engine_object_slots.end() ? script_object_type::none : it->second;
}

std::vector<std::pair<engine_object_slot, script_object_type>> get_engine_object_slots()
{
	return {engine_object_slots.begin(), engine_object_slots.end()};
}

void maybe_run_gc()
{
	if (allocations_since_last_gc - deallocations_since_last_gc > 700)
		run_gc();
}
