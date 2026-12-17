#pragma once
#include <filesystem>
#include <windows.h>
namespace inspector {
void open_json_window(HWND owner,const std::filesystem::path& project);
}
