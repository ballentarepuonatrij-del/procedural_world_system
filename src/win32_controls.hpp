#pragma once
#include <windows.h>
#include <exception>
#include <vector>

namespace planet {
std::vector<WORD> dialogTemplate(DWORD style,short width,short height);
HWND dialogControl(HWND parent,const wchar_t* type,const wchar_t* text,DWORD style,int id,int x,int y,int width,int height);
void dialogError(HWND parent,const std::exception& error);
}
