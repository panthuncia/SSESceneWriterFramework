// The SWF_Candidate export, the one that copies of ABI major 1 look for, and the host entry points. They share a translation unit so
// that a host referencing SWF_Embed_OnPostLoad always links the exports.
#include "core/AbiV1.h"
#include "core/Election.h"
#include "core/Log.h"
#include "core/Provider.h"
#include "swf/swf.hpp"
#include "swf/swf_embed.h"

#include <format>
#include <string>

namespace swf::inline SWF_NAMESPACE
{
	namespace
	{
		std::string Served(const SWF_CandidateInfo& info)
		{
			return info.abiOldestMajor == info.abiMajor ? std::to_string(info.abiMajor) : std::format("{} to {}", info.abiOldestMajor, info.abiMajor);
		}

		void LogElection(const election::ElectionReport& report)
		{
			const election::Candidate* provider = report.Provider();
			if (report.alreadyActive) {
				log::Debug("provider already elected: {} {}", provider->info.hostName, VersionString(provider->info.implVersion));
				return;
			}

			std::string list;
			for (const auto& candidate : report.candidates)
				list += std::format("{}{} {} (abi {}.{}, runtimes {:#x}) at {}", list.empty() ? "" : "; ",
					candidate.info.hostName, VersionString(candidate.info.implVersion), candidate.info.abiMajor,
					candidate.info.abiMinor, candidate.info.runtimeMask, election::detail::Utf8(candidate.path));
			log::Info("election: {} candidate(s): {}", report.candidates.size(), list);

			for (const size_t index : report.failed)
				log::Warn("election: {} failed to activate", report.candidates[index].info.hostName);

			// A copy's major is also what its host was built for.
			for (const auto& candidate : report.candidates)
				if (provider && !election::Serves(provider->info, candidate.info.abiMajor))
					log::Warn("election: {} is built for ABI {}, which {} does not serve (it serves {}), so it gets no scene writer events. {}",
						candidate.info.hostName, candidate.info.abiMajor, provider->info.hostName, Served(provider->info),
						candidate.info.abiMajor < provider->info.abiOldestMajor ? "Update it" : "Remove the pin from SceneWriterFramework.ini");

			if (provider)
				log::Info("election: provider is {} {}", provider->info.hostName, VersionString(provider->info.implVersion));
			else if (report.settings.disabled)
				log::Warn("election: disabled by SceneWriterFramework.ini");
			else if (report.runtime == 0)
				log::Warn("election: no SWF address tables for this game version");
			else
				log::Error("election: no candidate could activate; scene writer events are unavailable");
		}

		// This copy as major 1's election and clients see it. The election of every major decides, so the result is the same whether a
		// major 1 copy runs its own first or not.
		SWF_Result ActivateV1(uint32_t)
		{
			const election::ElectionReport report = election::Elect();
			LogElection(report);
			if (provider::State() == SWF_STATE_ACTIVE)
				return SWF_OK;
			if (report.Provider())
				return SWF_E_SUPERSEDED;
			return report.settings.disabled ? SWF_E_DISABLED : SWF_E_FAILED;
		}

		const void* GetApiV1(uint32_t abiMinorWanted)
		{
			return provider::GetApi(v1::kAbiMajor, abiMinorWanted);
		}

		const v1::CandidateInfo* CandidateV1()
		{
			static const v1::CandidateInfo info{
				sizeof(v1::CandidateInfo),
				v1::kAbiMajor,
				0,
				0,
				kImplVersion,
				kRuntimeMask,
				log::HostName(),
				&provider::State,
				&ActivateV1,
				&GetApiV1,
			};
			return &info;
		}

		const SWF_Api* PostLoad()
		{
			const election::ElectionReport report = election::Elect();
			LogElection(report);
			const election::Candidate* elected = report.Provider();
			if (!elected)
				return nullptr;
			const SWF_CandidateInfo& info = elected->info;
			if (!election::Serves(info, provider::kAbiMajor)) {
				log::Warn("this copy does not hook the engine, because {} {} at {} does. That one serves ABI {} and this copy's host needs ABI {}, so "
						  "the host gets no scene writer events. {}",
					info.hostName, VersionString(info.implVersion), election::detail::Utf8(elected->path), Served(info), provider::kAbiMajor,
					info.abiMajor < provider::kAbiMajor ? "Update that one, or remove the pin from SceneWriterFramework.ini" : "Update this one");
				return nullptr;
			}
			return static_cast<const SWF_Api*>(info.GetApi(provider::kAbiMajor, SWF_ABI_MINOR));
		}
	}
}

extern "C" __declspec(dllexport) const SWF_CandidateInfo* SWF_Candidate()
{
	namespace provider = swf::provider;
	static const SWF_CandidateInfo info{
		sizeof(SWF_CandidateInfo),
		provider::kAbiMajor,
		provider::kAbiOldestMajor,
		SWF_ABI_MINOR,
		swf::kImplVersion,
		swf::kRuntimeMask,
		swf::log::HostName(),
		&provider::State,
		&provider::Activate,
		&provider::GetApi,
	};
	return &info;
}

extern "C" __declspec(dllexport) const void* SWF_Candidate_v1()
{
	return swf::CandidateV1();
}

extern "C" void SWF_Embed_SetLogSink(SWF_LogSink sink)
{
	swf::log::SetSink(sink);
}

extern "C" const SWF_Api* SWF_Embed_OnPostLoad(void)
{
	return swf::PostLoad();
}
