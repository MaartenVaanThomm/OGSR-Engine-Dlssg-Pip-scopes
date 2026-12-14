#pragma once

// N6 M1 G-owned: per-level gameplay object lifetime for the rigid observer.
// levelObjectLifetime returns the current level generation of a live object,
// or 0 when the object is null, unregistered, revoked, or the exact
// -level_rigid gate is absent. Generations are assigned on the main thread in
// CObjectList::net_Register (one increment per new registration of a live
// object, never double-incremented), revoked on net_Unregister, and cleared
// on CObjectList::Load per level. Counter exhaustion sticks at 0. No address
// is ever emitted; only the numeric generation leaves this module.
// Object layouts are unchanged; all state lives in xr_object_list.cpp.
// Implementation: Muse Spark 1.3.
// Included after the engine PCH as normal (ENGINE_API comes from Engine.h).
class ENGINE_API CObject;

ENGINE_API unsigned int levelObjectLifetime(const CObject* object);
