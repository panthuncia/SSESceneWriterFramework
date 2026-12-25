// Copies of ABI major 1 in the same process. They know only each other's export, SWF_Candidate_v1, and would hook the engine a second
// time beside a provider they cannot see. So this copy has that export too (Candidate.cpp), and the election counts theirs.
//
// No copy serves the other's ABI: SWF_CallEvent's layout differs. The host left out gets no events, and the log says so.
#pragma once

#include "swf/swf.h"

namespace swf::inline SWF_NAMESPACE::v1
{
	inline constexpr const char* kCandidateExport = "SWF_Candidate_v1";
	inline constexpr uint32_t kAbiMajor = 1;

	/// Major 1's SWF_CandidateInfo.
	struct CandidateInfo
	{
		uint32_t size;
		uint32_t abiMajor;
		uint32_t abiMinor;
		uint32_t reserved;
		uint64_t implVersion;
		uint64_t runtimeMask;
		const char* hostName;
		uint32_t (*GetState)(void);
		SWF_Result (*Activate)(uint32_t candidateCount);
		const void* (*GetApi)(uint32_t abiMinorWanted);
	};
	static_assert(sizeof(CandidateInfo) == 64);

	using CandidateFn = const CandidateInfo* (*)(void);

	/// A major 1 copy as a candidate of the election. Its table is of no use here, so GetApi hands out none.
	inline SWF_CandidateInfo Translate(const CandidateInfo& info)
	{
		return { sizeof(SWF_CandidateInfo), info.abiMajor, info.abiMajor, info.abiMinor, info.implVersion, info.runtimeMask, info.hostName, info.GetState,
			info.Activate, [](uint32_t, uint32_t) -> const void* { return nullptr; } };
	}
}
