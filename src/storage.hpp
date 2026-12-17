#pragma once
#include "types.hpp"
#include <string>

namespace storage {

std::wstring getDataDir();
std::wstring getDataFilePath();

bool loadData(AppData& data);
bool saveData(const AppData& data);

std::wstring generateId();
int64_t nowEpochSec();

bool isAutoStartEnabled();
bool setAutoStartEnabled(bool enable);

std::string wideToUtf8(const std::wstring& w);
std::wstring utf8ToWide(const std::string& s);

} // namespace storage
