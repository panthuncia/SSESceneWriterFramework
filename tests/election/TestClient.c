/* A client-only mod in C: no embedded SWF, just the header-only loader. */
#include "swf/swf_loader.h"

__declspec(dllexport) const SWF_Api* TestClient_Connect(void)
{
	return SWF_Connect(SWF_ABI_MINOR);
}

/* A provider newer than any: none connects. */
__declspec(dllexport) const SWF_Api* TestClient_ConnectFuture(void)
{
	return SWF_Connect(SWF_ABI_MINOR + 1);
}

/* Built for the next ABI major. */
__declspec(dllexport) const void* TestClient_ConnectNextMajor(void)
{
	const SWF_CandidateInfo* provider = SWF_FindProvider();
	return provider ? provider->GetApi(SWF_ABI_MAJOR + 1, 0) : NULL;
}

__declspec(dllexport) SWF_Result TestClient_Why(void)
{
	SWF_Result why = SWF_E_INVALID;
	SWF_ConnectOrWhy(SWF_ABI_MINOR, &why);
	return why;
}
