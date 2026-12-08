#pragma once

#include "..\SearchPresetCatalog.h"

void OpenFullRegexHelp(HWND owner, FbeSearchPresets::SearchUiContext context);
void OpenScriptingApiHelp(HWND owner);
void OpenProfileTransferHelp(HWND owner);
bool RunScriptingApiHelpMenuSmoke(HWND owner, UINT command, CStringA& report);
bool RunRegexHelpLauncherRuntimeSmoke(CStringA& report);
