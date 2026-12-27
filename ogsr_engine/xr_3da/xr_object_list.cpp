#include "stdafx.h"
#include "igame_level.h"
#include "igame_persistent.h"

#include "xrSheduler.h"
#include "xr_object_list.h"

#include "xr_object.h"
#include "NET_Server_Trash/net_utils.h"
#include "../Include/level_object_lifetime.h"
#include "../Include/level_hand_identity.h" // N6.3: hand slot/lifetime publish + revoke

#include <cstring>
#include <cwchar>
#include <mutex>
#include <shellapi.h>

extern ENGINE_API bool g_level_collect;

#include "CustomHUD.h"
#include "../xrGame/ImmersionReplay.h"

class fClassEQ
{
    CLASS_ID cls;

public:
    fClassEQ(CLASS_ID C) : cls(C) {};
    IC bool operator()(CObject* O) { return cls == O->CLS_ID; }
};

constexpr bool debug_destroy{};

CObjectList::~CObjectList()
{
    R_ASSERT(objects_active.empty());
    R_ASSERT(objects_sleeping.empty());
    R_ASSERT(destroy_queue.empty());
}

CObject* CObjectList::FindObjectByName(const shared_str& name)
{
    for (auto I = objects_active.begin(); I != objects_active.end(); I++)
        if ((*I)->cName().equal(name))
            return (*I);
    for (auto I = objects_sleeping.begin(); I != objects_sleeping.end(); I++)
        if ((*I)->cName().equal(name))
            return (*I);
    return nullptr;
}
CObject* CObjectList::FindObjectByName(LPCSTR name) { return FindObjectByName(shared_str(name)); }

CObject* CObjectList::FindObjectByCLS_ID(CLASS_ID cls)
{
    {
        auto O = std::find_if(objects_active.begin(), objects_active.end(), fClassEQ(cls));
        if (O != objects_active.end())
            return *O;
    }
    {
        auto O = std::find_if(objects_sleeping.begin(), objects_sleeping.end(), fClassEQ(cls));
        if (O != objects_sleeping.end())
            return *O;
    }

    return nullptr;
}

void CObjectList::o_remove(Objects& v, CObject* O)
{
    auto _i = std::find(v.begin(), v.end(), O);
    if (_i != v.end())
        v.erase(_i);
}

void CObjectList::o_activate(CObject* O)
{
    VERIFY(O && O->processing_enabled());
    o_remove(objects_sleeping, O);
    objects_active.push_back(O);
    O->MakeMeCrow();
}
void CObjectList::o_sleep(CObject* O)
{
    VERIFY(O && !O->processing_enabled());
    o_remove(objects_active, O);
    objects_sleeping.push_back(O);
    O->MakeMeCrow();
}

void CObjectList::SingleUpdate(CObject* O)
{
    if (O->getDestroy() && (Device.dwFrame != O->dwFrame_UpdateCL))
    {
        // Msg("- !!!processing_enabled ->destroy_queue.push_back %s[%d] frame [%d]", O->cName().c_str(), O->ID(), Device.dwFrame);
        //  if (std::find(destroy_queue.begin(), destroy_queue.end(), O) == destroy_queue.end())
        //      destroy_queue.push_back(O);
        return;
    }
    else if (O->H_Parent() && (O->H_Parent()->getDestroy() || O->H_Root()->getDestroy()))
    {
        // Msg("! ERROR: incorrect destroy sequence for object[%d:%s], section[%s], parent[%d:%s]", O->ID(), *O->cName(), *O->cNameSect(), O->H_Parent()->ID(),
        // *O->H_Parent()->cName());
        //  if (std::find(destroy_queue.begin(), destroy_queue.end(), O) == destroy_queue.end())
        //      destroy_queue.push_back(O);
        return;
    }

    TracyMessageL(O->cNameSect().c_str());

    O->IAmNotACrowAnyMore(); // важно !! надо делать всегда даже если не нужно вызывать  UpdateCL
    O->dwFrame_AsCrow = (u32)-1;

    if (Device.dwFrame == O->dwFrame_UpdateCL)
    {
#ifdef DEBUG
        if (O->getDestroy())
            Msg("- !!!processing_enabled ->destroy_queue.push_back %s[%d] frame [%d]", O->cName().c_str(), O->ID(), Device.dwFrame);
#endif // #ifdef DEBUG

        return;
    }

    if (!O->processing_enabled())
    {
#ifdef DEBUG
        if (O->getDestroy())
            Msg("- !!!processing_enabled ->destroy_queue.push_back %s[%d] frame [%d]", O->cName().c_str(), O->ID(), Device.dwFrame);
#endif // #ifdef DEBUG

        return;
    }

    if (O->H_Parent())
        SingleUpdate(O->H_Parent());

    Device.Statistic->UpdateClient_updated++;
    O->dwFrame_UpdateCL = Device.dwFrame;

    O->UpdateCL();

    VERIFY3(O->dbg_update_cl == Device.dwFrame, "Broken sequence of calls to 'UpdateCL'", *O->cName());

    if (O->getDestroy() && (Device.dwFrame != O->dwFrame_UpdateCL))
    {
        Msg("- !!!processing_enabled ->destroy_queue.push_back %s[%d] frame [%d]", O->cName().c_str(), O->ID(), Device.dwFrame);
        // if (std::find(destroy_queue.begin(), destroy_queue.end(), O) == destroy_queue.end())
        //     destroy_queue.push_back(O);
        return;
    }
    if (O->H_Parent() && (O->H_Parent()->getDestroy() || O->H_Root()->getDestroy()))
    {
        // Push to destroy-queue if it isn't here already
        Msg("! ERROR: incorrect destroy sequence for object[%d:%s], section[%s], parent[%d:%s]", O->ID(), *O->cName(), *O->cNameSect(), O->H_Parent()->ID(),
            *O->H_Parent()->cName());
    }

#ifdef DEBUG
    if (O->getDestroy())
        Msg("- !!!processing_enabled ->destroy_queue.push_back %s[%d] frame [%d]", O->cName().c_str(), O->ID(), Device.dwFrame);
#endif // #ifdef DEBUG
}

void CObjectList::Update(bool bForce)
{
    // merge parallel crows
    if (!m_parallel_crows.empty())
    {
        // Parallel crows
        for (auto* O : m_parallel_crows)
        {
            m_crows.push_back(O);
        }
        m_parallel_crows.clear();
    }

    if ((!Device.Paused() && Device.fTimeDelta > EPS_S) || bForce)
    {
        ZoneScoped;

        xr_vector<CObject*> primary_crows;

        {
            primary_crows.insert(primary_crows.end(), m_crows.cbegin(), m_crows.cend());
            m_crows.clear();
        }

        Device.Statistic->UpdateClient.Begin();
        Device.Statistic->UpdateClient_updated = 0;
        Device.Statistic->UpdateClient_crows = primary_crows.size();
        Device.Statistic->UpdateClient_active = objects_active.size();
        Device.Statistic->UpdateClient_total = objects_active.size() + objects_sleeping.size();

        if (!bForce && ImmersionReplay::ReferenceUpdatesAll())
        {
            // Reference mode: which objects were rendered (the crow list) decides nothing. Every active object
            // updates each tick, in object id order; SingleUpdate still updates a parent first.
            for (auto* obj : primary_crows)
            {
                obj->IAmNotACrowAnyMore();
                obj->dwFrame_AsCrow = (u32)-1;
            }
            xr_vector<CObject*> all(objects_active.begin(), objects_active.end());
            std::sort(all.begin(), all.end(), [](const CObject* a, const CObject* b) { return a->ID() < b->ID(); });
            for (auto* obj : all)
                SingleUpdate(obj);
        }
        else
        {
            for (auto* obj_dup : bForce ? objects_active : primary_crows) // bForce только при удалении уровня
            {
                SingleUpdate(obj_dup);
            }
        }

        Device.Statistic->UpdateClient.End();
    }

    // Destroy
    ProcessDestroyQueue();
}

void CObjectList::ProcessDestroyQueue()
{
    // Destroy
    if (!destroy_queue.empty())
    {
        // Info
        for (auto oit = objects_active.begin(); oit != objects_active.end(); oit++)
            for (int it = destroy_queue.size() - 1; it >= 0; it--)
            {
                (*oit)->net_Relcase(destroy_queue[it]);
            }
        for (auto oit = objects_sleeping.begin(); oit != objects_sleeping.end(); oit++)
            for (int it = destroy_queue.size() - 1; it >= 0; it--)
                (*oit)->net_Relcase(destroy_queue[it]);

        for (int it = destroy_queue.size() - 1; it >= 0; it--)
        {
            auto* obj = destroy_queue.at(it);
            Sound->object_relcase(obj);
            g_hud->net_Relcase(obj);
        }

        auto It = m_relcase_callbacks.begin();
        auto Ite = m_relcase_callbacks.end();
        for (; It != Ite; ++It)
        {
            VERIFY((*It->m_ID) == (It - m_relcase_callbacks.begin()));
            auto dIt = destroy_queue.begin();
            auto dIte = destroy_queue.end();
            for (; dIt != dIte; ++dIt)
            {
                It->m_Callback(*dIt);
            }
        }

        // Destroy
        for (int it = destroy_queue.size() - 1; it >= 0; it--)
        {
            CObject* O = destroy_queue[it];

            O->setDestroy(TRUE); //https://github.com/OGSR/OGSR_Engine_private/commit/406a9d3766bbb726d39c9a73f4038634261d65a4

            if (debug_destroy)
                Msg("Destroying object[%x][%x] [%d][%s] frame[%d]", smart_cast<void*>(O), O, O->ID(), *O->cName(), Device.dwFrame);

            O->net_Destroy();
            Destroy(O);
        }
        destroy_queue.clear();
    }
}

namespace {
// N6.1: per-ID registration generation for exact -vk_rigid / -r4_rigid runs
// (ported from DX12 N6 M1 06b78850d, with the later off-main-thread spawn fix:
// delayed trader and monster spawns with children register on the seqParallel
// worker, so every table access is guarded by a scoped mutex once the switch
// parsed on). File-local state only: no header or CObject layout changes.
// Generations are scoped to each level (cleared on Load), incremented once per
// new live registration, revoked on unregister, and a counter exhaustion sticks
// at 0. No logging and no engine calls happen while the lock is held, and the
// gameplay registration itself (map_NETID) is untouched. Gate and port by
// Claude Sonnet 5.5 (Anthropic, claude-sonnet-5-5), 14 December 2026.
//
// N6.2: the exact -vk_skin / -r4_skin switches add the registration audit rows
// LEVELACTOR <dev> add|remove <object> <lifetime>, ported unchanged in behaviour
// from DX12 N6 M2 070a99a90 (Muse Spark 1.3; port by Claude Sonnet 5.5). A row is
// written only for a real new registration or a real matching unregistration,
// outside the lock, with the same frame the engine reports; a pointer that
// registers again without an intervening unregister logs nothing, and an
// exhausted id (generation 0) never logs. Spawns on the seqParallel worker
// register through the same guarded path, so rows can come from that thread.
std::once_flag rigidGateFlag;
bool rigidGateOn = false;
bool skinGateOn = false;
std::mutex lifetimeMutex;

void rigidEnsureGate()
{
    std::call_once(rigidGateFlag, [] {
        int argc = 0;
        if (auto* argv = CommandLineToArgvW(GetCommandLineW(), &argc))
        {
            for (int i = 1; i < argc; ++i)
            {
                if (std::wcscmp(argv[i], L"-vk_rigid") == 0 || std::wcscmp(argv[i], L"-r4_rigid") == 0 ||
                    (g_level_collect && std::wcscmp(argv[i], L"-level_rigid") == 0))
                    rigidGateOn = true;
                else if (std::wcscmp(argv[i], L"-vk_skin") == 0 || std::wcscmp(argv[i], L"-r4_skin") == 0 ||
                    (g_level_collect && std::wcscmp(argv[i], L"-level_skin") == 0))
                    skinGateOn = true;
            }
            LocalFree(argv);
        }
    });
}

constexpr u16 rigidMaxID = 0xffff;
u32 rigidGeneration[rigidMaxID]{};
const CObject* rigidOwner[rigidMaxID]{};
bool rigidExhausted[rigidMaxID]{};

void rigidClear()
{
    std::memset(rigidGeneration, 0, sizeof(rigidGeneration));
    std::memset(rigidOwner, 0, sizeof(rigidOwner));
    std::memset(rigidExhausted, 0, sizeof(rigidExhausted));
}
} // namespace

unsigned int levelObjectLifetime(const CObject* object)
{
    if (!object)
        return 0;
    rigidEnsureGate();
    if (!rigidGateOn)
        return 0;
    const u16 id = object->ID();
    if (id >= rigidMaxID)
        return 0;
    std::lock_guard<std::mutex> lock(lifetimeMutex);
    if (rigidOwner[id] != object)
        return 0;
    return rigidGeneration[id];
}

namespace {
// N6.3: player-hand identity for exact -level_hands runs (ported unchanged in behaviour
// from DX12 N6 M3 7a325cf95 + 190843e99, Muse Spark 1.3; port by Claude Sonnet 5.5
// (Anthropic, claude-sonnet-5-5), 14 December 2026). File-local state
// only: no header or class layout changes. The two live player_hud hand
// visuals (slot 1 = m_model, slot 2 = m_model_2) share one nonzero monotonic
// pair lifetime assigned at each successful player_hud::load, even when the
// allocator reuses an address; revoked before reload or destruction. Identity
// is the live IRenderVisual pointer only: no names, no masks. Every table
// access is guarded by a scoped mutex once -level_hands parses on (bind,
// revoke and lookup alike), so render-thread reads observe a settled pair.
// Config parsing is once-only and thread-safe. No logging and no engine calls
// happen while the lock is held; gameplay registration is untouched. Binds
// fail closed: invalid or duplicate pairs are refused without touching the
// table, and a wrapped-around counter clears the table and sticks at 0, so no
// identity is ever claimed without a nonzero lifetime.
std::once_flag handsGateFlag;
bool handsGateOn = false;
bool handsExhausted = false;
std::mutex handsMutex;
const void* handsVisual[2]{};
unsigned handsLifetime = 0;

void handsEnsureGate()
{
    std::call_once(handsGateFlag, [] {
        int argc = 0;
        if (auto* argv = CommandLineToArgvW(GetCommandLineW(), &argc))
        {
            for (int i = 1; i < argc; ++i)
            {
                if (std::wcscmp(argv[i], L"-level_hands") == 0)
                    handsGateOn = true;
            }
            LocalFree(argv);
        }
    });
}
} // namespace

unsigned levelHandSlot(const void* renderVisual, unsigned& lifetime)
{
    lifetime = 0;
    if (!renderVisual)
        return 0;
    handsEnsureGate();
    if (!handsGateOn)
        return 0;
    std::lock_guard<std::mutex> lock(handsMutex);
    for (unsigned i = 0; i < 2; ++i)
    {
        if (handsVisual[i] == renderVisual)
        {
            lifetime = handsLifetime;
            return i + 1;
        }
    }
    return 0;
}

unsigned levelHandBind(const void* hand1, const void* hand2)
{
    handsEnsureGate();
    if (!handsGateOn)
        return 0;
    if (hand1 == nullptr || hand2 == nullptr || hand1 == hand2)
        return 0;
    std::lock_guard<std::mutex> lock(handsMutex);
    if (handsExhausted)
        return 0;
    const unsigned next = handsLifetime + 1;
    if (next == 0)
    {
        handsExhausted = true;
        handsLifetime = 0;
        handsVisual[0] = nullptr;
        handsVisual[1] = nullptr;
        return 0;
    }
    handsLifetime = next;
    handsVisual[0] = hand1;
    handsVisual[1] = hand2;
    return handsLifetime;
}

void levelHandUnbind(const void* renderVisual)
{
    if (!renderVisual)
        return;
    handsEnsureGate();
    if (!handsGateOn)
        return;
    std::lock_guard<std::mutex> lock(handsMutex);
    for (auto& slot : handsVisual)
    {
        if (slot == renderVisual)
            slot = nullptr;
    }
}

namespace {
std::once_flag equipmentGateFlag;
bool equipmentGateOn = false;
bool equipmentExhausted = false;
std::mutex equipmentMutex;
const void* equipmentVisual{};
unsigned equipmentCounter = 0;

void equipmentEnsureGate()
{
    std::call_once(equipmentGateFlag, [] {
        int argc = 0;
        if (auto* argv = CommandLineToArgvW(GetCommandLineW(), &argc))
        {
            for (int i = 1; i < argc; ++i)
            {
                if (std::wcscmp(argv[i], L"-level_fx") == 0)
                    equipmentGateOn = true;
            }
            LocalFree(argv);
        }
        equipmentGateOn = equipmentGateOn && g_level_collect;
    });
}
} // namespace

unsigned levelEquipmentSlot(const void* renderVisual, unsigned& lifetime)
{
    lifetime = 0;
    if (!renderVisual)
        return 0;
    equipmentEnsureGate();
    if (!equipmentGateOn)
        return 0;
    std::lock_guard<std::mutex> lock(equipmentMutex);
    if (equipmentVisual != renderVisual || equipmentCounter == 0)
        return 0;
    lifetime = equipmentCounter;
    return 1;
}

unsigned levelEquipmentBind(const void* renderVisual)
{
    equipmentEnsureGate();
    if (!equipmentGateOn || !renderVisual)
        return 0;
    std::lock_guard<std::mutex> lock(equipmentMutex);
    if (equipmentExhausted)
        return 0;
    if (equipmentVisual == renderVisual)
        return equipmentCounter;
    const unsigned next = equipmentCounter + 1;
    if (next == 0)
    {
        equipmentExhausted = true;
        equipmentCounter = 0;
        equipmentVisual = nullptr;
        return 0;
    }
    equipmentVisual = renderVisual;
    equipmentCounter = next;
    return equipmentCounter;
}

bool levelEquipmentEnabled()
{
    equipmentEnsureGate();
    return equipmentGateOn;
}

void levelEquipmentUnbind(const void* renderVisual)
{
    if (!renderVisual)
        return;
    equipmentEnsureGate();
    if (!equipmentGateOn)
        return;
    std::lock_guard<std::mutex> lock(equipmentMutex);
    if (equipmentVisual == renderVisual)
        equipmentVisual = nullptr;
}

void levelEquipmentUnbind()
{
    equipmentEnsureGate();
    if (!equipmentGateOn)
        return;
    std::lock_guard<std::mutex> lock(equipmentMutex);
    equipmentVisual = nullptr;
}

void CObjectList::net_Register(CObject* O)
{
    R_ASSERT(O && O->ID() < 0xffff);

    rigidEnsureGate();
    const u16 id = O->ID();
    bool logAdd = false;
    u32 addLifetime = 0;
    if (rigidGateOn)
    {
        std::lock_guard<std::mutex> lock(lifetimeMutex);
        if (rigidOwner[id] != O && !rigidExhausted[id])
        {
            rigidOwner[id] = O;
            const u32 next = rigidGeneration[id] + 1;
            if (next == 0)
            {
                rigidExhausted[id] = true;
                rigidGeneration[id] = 0;
            }
            else
            {
                rigidGeneration[id] = next;
                if (skinGateOn)
                {
                    addLifetime = next;
                    logAdd = true;
                }
            }
        }
    }

    map_NETID[id] = O;

    if (logAdd)
        Msg("LEVELACTOR %u add %u %u", Device.dwFrame, static_cast<unsigned>(id), addLifetime);
}

void CObjectList::net_Unregister(CObject* O)
{
    const u16 id = O->ID();
    if (id < 0xffff) // demo_spectator can have 0xffff
    {
        rigidEnsureGate();
        bool logRemove = false;
        u32 removeLifetime = 0;
        if (rigidGateOn)
        {
            std::lock_guard<std::mutex> lock(lifetimeMutex);
            if (rigidOwner[id] == O)
            {
                removeLifetime = rigidGeneration[id];
                rigidOwner[id] = nullptr;
                // Only a matching owner logs, and never a zero lifetime:
                // exhaustion sticks at 0 and an unregistered id has none.
                if (skinGateOn && removeLifetime != 0)
                    logRemove = true;
            }
        }
        map_NETID[id] = nullptr;
        if (logRemove)
            Msg("LEVELACTOR %u remove %u %u", Device.dwFrame, static_cast<unsigned>(id), removeLifetime);
    }
}

constexpr bool g_Dump_Export_Obj{};

// Simp: net_exported_objects добавлено в OGSR, при адаптации ЗП учесть это!
u32 CObjectList::net_Export(NET_Packet* _Packet, u32 start, u32 max_object_size, std::vector<CObject*>* net_exported_objects)
{
    if (g_Dump_Export_Obj)
        Msg("---- net_export --- ");

    NET_Packet& Packet = *_Packet;
    u32 position;
    for (; start < objects_active.size() + objects_sleeping.size(); start++)
    {
        CObject* P = (start < objects_active.size()) ? objects_active[start] : objects_sleeping[start - objects_active.size()];
        if (P->net_Relevant() && !P->getDestroy())
        {
            Packet.w_u16(u16(P->ID()));
            Packet.w_chunk_open8(position);
            // Msg						("cl_export: %d '%s'",P->ID(),*P->cName());
            P->net_Export(Packet);

            if (net_exported_objects)
                net_exported_objects->push_back(P);

#ifdef DEBUG
            u32 size = u32(Packet.w_tell() - position) - sizeof(u8);
            if (size >= 256)
            {
                Debug.fatal(DEBUG_INFO, "Object [%s][%d] exceed network-data limit\n size=%d, Pend=%d, Pstart=%d", *P->cName(), P->ID(), size, Packet.w_tell(), position);
            }
#endif
            if (g_Dump_Export_Obj)
            {
                u32 size = u32(Packet.w_tell() - position) - sizeof(u8);
                Msg("* %s : %d", *(P->cNameSect()), size);
            }
            Packet.w_chunk_close8(position);
            //			if (0==(--count))
            //				break;
            if (max_object_size >= (NET_PacketSizeLimit - Packet.w_tell()))
                break;
        }
    }
    if (g_Dump_Export_Obj)
        Msg("------------------- ");
    return start + 1;
}

constexpr bool g_Dump_Import_Obj{};

void CObjectList::net_Import(NET_Packet* Packet)
{
    if (g_Dump_Import_Obj)
        Msg("---- net_import --- ");

    while (!Packet->r_eof())
    {
        u16 ID;
        Packet->r_u16(ID);
        u8 size;
        Packet->r_u8(size);
        CObject* P = net_Find(ID);
        if (P)
        {
            u32 rsize = Packet->r_tell();

            P->net_Import(*Packet);

            if (g_Dump_Import_Obj)
                Msg("* %s : %d - %d", *(P->cNameSect()), size, Packet->r_tell() - rsize);
        }
        else
            Packet->r_advance(size);
    }

    if (g_Dump_Import_Obj)
        Msg("------------------- ");
}

void CObjectList::o_crow(CObject* O)
{
    if (O->dwFrame_AsCrow == Device.dwFrame)
    {
        // already processed
        return;
    }

    O->dwFrame_AsCrow = Device.dwFrame;

    if (Device.OnMainThread())
    {
        VERIFY(std::find(m_crows.begin(), m_crows.end(), O) == m_crows.end());
        m_crows.push_back(O);
    }
    else
    {
        m_parallel_crows.push_back(O);
    }
}

void CObjectList::Load()
{
    R_ASSERT(objects_active.empty() && destroy_queue.empty() && objects_sleeping.empty());
    rigidEnsureGate();
    if (rigidGateOn) // [N6.1] generations are scoped to each level
    {
        std::lock_guard<std::mutex> lock(lifetimeMutex);
        rigidClear();
    }
}

void CObjectList::Unload()
{
    if (!objects_sleeping.empty() || !objects_active.empty())
        Msg("! objects-leaked: %d", objects_sleeping.size() + objects_active.size());

    // Destroy objects
    while (!objects_sleeping.empty())
    {
        CObject* O = objects_sleeping.back();
        Msg("! [%x] s[%4d]-[%s]-[%s]", O, O->ID(), *O->cNameSect(), *O->cName());
        O->setDestroy(TRUE);

        if (debug_destroy)
            Msg("Destroying object [%d][%s]", O->ID(), *O->cName());

        O->net_Destroy();
        Destroy(O);
    }
    while (!objects_active.empty())
    {
        CObject* O = objects_active.back();
        Msg("! [%x] a[%4d]-[%s]-[%s]", O, O->ID(), *O->cNameSect(), *O->cName());
        O->setDestroy(TRUE);

        if (debug_destroy)
            Msg("Destroying object [%d][%s]", O->ID(), *O->cName());

        O->net_Destroy();
        Destroy(O);
    }
}

CObject* CObjectList::Create(LPCSTR name)
{
    CObject* O = g_pGamePersistent->ObjectPool.create(name);
    //	Msg("CObjectList::Create [%x]%s", O, name);
    objects_sleeping.push_back(O);
    return O;
}

void CObjectList::Destroy(CObject* O)
{
    if (0 == O)
        return;
    net_Unregister(O);

    {
        std::erase(m_crows, O);
    }

    // active/inactive
    auto _i = std::find(objects_active.begin(), objects_active.end(), O);
    if (_i != objects_active.end())
    {
        objects_active.erase(_i);
        VERIFY(std::find(objects_active.begin(), objects_active.end(), O) == objects_active.end());
        VERIFY(std::find(objects_sleeping.begin(), objects_sleeping.end(), O) == objects_sleeping.end());
    }
    else
    {
        auto _ii = std::find(objects_sleeping.begin(), objects_sleeping.end(), O);
        if (_ii != objects_sleeping.end())
        {
            objects_sleeping.erase(_ii);
            VERIFY(std::find(objects_sleeping.begin(), objects_sleeping.end(), O) == objects_sleeping.end());
        }
        else
            FATAL("! Unregistered object being destroyed");
    }

    g_pGamePersistent->ObjectPool.destroy(O);
}

void CObjectList::relcase_register(RELCASE_CALLBACK cb, int* ID)
{
#ifdef DEBUG
    auto It = std::find(m_relcase_callbacks.begin(), m_relcase_callbacks.end(), cb);
    VERIFY(It == m_relcase_callbacks.end());
#endif
    *ID = m_relcase_callbacks.size();
    m_relcase_callbacks.emplace_back(ID, cb);
}

void CObjectList::relcase_unregister(int* ID)
{
    VERIFY(m_relcase_callbacks[*ID].m_ID == ID);
    m_relcase_callbacks[*ID] = m_relcase_callbacks.back();
    *m_relcase_callbacks.back().m_ID = *ID;
    m_relcase_callbacks.pop_back();
}

void CObjectList::dump_list(Objects& v, LPCSTR reason)
{
    auto it = v.begin();
    auto it_e = v.end();
    Msg("----------------dump_list [%s]", reason);
    for (; it != it_e; ++it)
        Msg("%x - name [%s] ID[%d] parent[%s] getDestroy()=[%s]", (*it), (*it)->cName().c_str(), (*it)->ID(), ((*it)->H_Parent()) ? (*it)->H_Parent()->cName().c_str() : "",
            ((*it)->getDestroy()) ? "yes" : "no");
}

bool CObjectList::dump_all_objects()
{
    dump_list(destroy_queue, "destroy_queue");
    dump_list(objects_active, "objects_active");
    dump_list(objects_sleeping, "objects_sleeping");
    dump_list(m_crows, "main_crows");
    return false;
}

void CObjectList::register_object_to_destroy(CObject* object_to_destroy)
{
    VERIFY(!registered_object_to_destroy(object_to_destroy));
    //	Msg("CObjectList::register_object_to_destroy [%x]", object_to_destroy);
    destroy_queue.push_back(object_to_destroy);

    auto it = objects_active.begin();
    auto it_e = objects_active.end();
    for (; it != it_e; ++it)
    {
        CObject* O = *it;
        if (!O->getDestroy() && O->H_Parent() == object_to_destroy)
        {
            Msg("setDestroy called, but not-destroyed child found parent[%d] child[%d]", object_to_destroy->ID(), O->ID(), Device.dwFrame);
            O->setDestroy(TRUE);
        }
    }

    it = objects_sleeping.begin();
    it_e = objects_sleeping.end();
    for (; it != it_e; ++it)
    {
        CObject* O = *it;
        if (!O->getDestroy() && O->H_Parent() == object_to_destroy)
        {
            Msg("setDestroy called, but not-destroyed child found parent[%d] child[%d]", object_to_destroy->ID(), O->ID(), Device.dwFrame);
            O->setDestroy(TRUE);
        }
    }
}

#ifdef DEBUG
bool CObjectList::registered_object_to_destroy(const CObject* object_to_destroy) const
{
    return (std::find(destroy_queue.begin(), destroy_queue.end(), object_to_destroy) != destroy_queue.end());
}
#endif // DEBUG
