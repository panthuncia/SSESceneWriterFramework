#pragma once

#include "core/Version.h"

#include <cstdint>

namespace swf::inline SWF_NAMESPACE::switches
{
	/// A switch's selected child whose revision is behind the switch's.
	struct StaleChild
	{
		void* child = nullptr;
		std::uint32_t index = 0;
		std::uint32_t childRevision = 0;
		std::uint32_t revision = 0;
	};

	/// True, with the child, when NiSwitchNode::OnVisible would update `node`'s selected child before culling it.
	bool Stale(const void* node, StaleChild& out);

	/// The child revisions' SetAt, once SWF_CAP_SWITCH_CHILD_CALLS installs. Update needs it.
	void Bind(std::uintptr_t setRevision);
	bool Bound();

	/// True while something subscribes to SWF_HOOK_SWITCH_CHILD_UPDATE. Without a subscriber the engine's OnVisible makes its own write.
	bool Followed();

	/// OnVisible's write for a stale child, between SWF_HOOK_SWITCH_CHILD_UPDATE's PRE and POST: its revision marked current, then
	/// its downward update with the switch's update time.
	void Update(void* node, const StaleChild& stale);
}
