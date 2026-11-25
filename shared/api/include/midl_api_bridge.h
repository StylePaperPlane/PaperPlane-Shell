#pragma once

#include <Windows.h>

#ifdef __cplusplus
extern "C" {
#endif

FARPROC __cdecl ResolveNdrClientCall2Api(void);
FARPROC __cdecl ResolveNdrAsyncClientCallApi(void);

#ifdef __cplusplus
}
#endif
