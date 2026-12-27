#pragma once

// N6 M3 G-owned: player-hand identity for the -level_hands observer.
// levelHandSlot resolves the actual IRenderVisual behind each player_hud hand
// (slot 1 = m_model, slot 2 = m_model_2) to its pair lifetime, or slot 0 with
// a zero lifetime for anything else. Lifetimes are nonzero monotonic pair
// generations assigned at each successful player_hud::load, even when the
// allocator reuses an address, and revoked before reload or destruction.
// Identity is the live pointer only: no names, no masks, and no address ever
// leaves this module besides the numeric slot and lifetime. All state lives in
// xr_object_list.cpp; object and class layouts are unchanged. The table is
// only populated under the exact -level_hands gate, so older modes observe
// nothing and gameplay is unaffected. Binds fail closed: invalid or duplicate
// pairs are refused, and counter exhaustion clears the table and sticks at 0
// with no wrap.
// Implementation: Muse Spark 1.3.
// Included after the engine PCH as normal (ENGINE_API comes from Engine.h).

ENGINE_API unsigned levelHandSlot(const void* renderVisual, unsigned& lifetime);
ENGINE_API unsigned levelHandBind(const void* hand1, const void* hand2);
ENGINE_API void levelHandUnbind(const void* renderVisual);

// N7 M4 primary attached HUD item identity for the exact -level_fx observer.
// This is independent of levelHandSlot: slot 1 is the live m_attached_items[0]
// model's IRenderVisual, with a nonzero generation for that attachment
// lifetime. Stable rebinding of the same live visual keeps its generation;
// callers revoke it before replacing, detaching, reloading or deleting it.
// No identifiers, model names or ordinals are involved, and the class layout
// is unchanged.
// Equipment extension: mai-code-2.
ENGINE_API unsigned levelEquipmentSlot(const void* renderVisual, unsigned& lifetime);
ENGINE_API unsigned levelEquipmentBind(const void* renderVisual, const char* section = nullptr);
// Section of the bound attachment, for the -level_equip_names log row ("-" when unknown).
ENGINE_API void levelEquipmentSection(char* out, unsigned size);
ENGINE_API bool levelEquipmentEnabled();
ENGINE_API void levelEquipmentUnbind(const void* renderVisual);
ENGINE_API void levelEquipmentUnbind();
