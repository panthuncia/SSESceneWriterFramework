#pragma once

#include "core/Version.h"

namespace swf::inline SWF_NAMESPACE::provider
{
	/// The ABI majors this copy serves as the provider. An older one needs its own table in GetApi.
#if defined(SWF_TESTING_NEXT_MAJOR)
	inline constexpr uint32_t kAbiMajor = SWF_ABI_MAJOR + 1, kAbiOldestMajor = SWF_ABI_MAJOR;
#elif defined(SWF_TESTING_NEXT_MAJOR_ALONE)
	inline constexpr uint32_t kAbiMajor = SWF_ABI_MAJOR + 1, kAbiOldestMajor = SWF_ABI_MAJOR + 1;
#else
	inline constexpr uint32_t kAbiMajor = SWF_ABI_MAJOR, kAbiOldestMajor = SWF_ABI_MAJOR;
#endif

	uint32_t State();

	/// Verifies and installs every family once; later calls return the cached result.
	/// Returns SWF_E_SUPERSEDED, without caching, if another candidate is already active.
	SWF_Result Activate(uint32_t candidateCount);

	/// The API table of an ABI major if this copy is the active provider and serves it at `abiMinorWanted`.
	const void* GetApi(uint32_t abiMajor, uint32_t abiMinorWanted);

#ifdef SWF_TESTING
	namespace testing
	{
		void ForceActivateFailure(bool fail);
		uint32_t InstallCount();
	}
#endif
}
