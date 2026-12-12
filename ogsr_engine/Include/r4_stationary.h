#pragma once

namespace r4_stationary
{
// C++17 inline storage is shared by the engine's static libraries in the monolithic exe.
// Zero means unarmed; consumers and the replay marker run on the engine thread.
inline unsigned startFrame = 0;
}
