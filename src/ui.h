#pragma once
#include "common.h"

// Runs the interactive GDI+ GUI. Returns process exit code.
int RunGuiApp(HINSTANCE hInstance, int nCmdShow);
// Developer verification: drives the real GUI event handlers invisibly and writes PNG frames + a log.
int RunGuiSelfTest(HINSTANCE hInstance, const std::wstring& outputDir);
