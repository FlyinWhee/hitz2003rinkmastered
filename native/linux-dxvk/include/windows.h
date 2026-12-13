/* Linux (DXVK-native) stand-in for <windows.h>: the toolkit's POSIX Win32 layer (win32_compat.h, types from
 * xbox_winnt.h) plus the extra calls our own files use (hitz_win32_extra.h). The renderer's D3D11 headers come
 * from DXVK-native (see ../README.md). */
#pragma once
#include "win32_compat.h"
/* COM and the D3D11 headers' Win32 types from DXVK-native (most of them are the same typedefs as the
 * toolkit's: C11 allows a typedef to be repeated when the type is identical). */
#include "windows_base.h"
#include "unknwn.h"
