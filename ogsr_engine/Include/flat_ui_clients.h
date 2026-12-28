// Visits the live seqRender clients in the order CRegistrator::Process would call them, for the Vulkan
// flat UI path, which does not run seqRender itself. Std only.
// Author: Claude Sonnet 5.6 (claude-sonnet-5-6)
#pragma once

#include <cstddef>

namespace flat_ui
{
// entries: CRegistrator<pureRender>::R, already sorted by priority. A removed client keeps its entry with
// the invalid priority until the next resort.
// A visited client must not add or remove clients.
template <class Entries, class Visit>
void VisitLive(const Entries& entries, unsigned removedPriority, Visit&& visit)
{
    for (std::size_t i = 0; i < entries.size(); ++i)
        if (static_cast<unsigned>(entries[i].Prio) != removedPriority)
            visit(entries[i].Object);
}
} // namespace flat_ui
