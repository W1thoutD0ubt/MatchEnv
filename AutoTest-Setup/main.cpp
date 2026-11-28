#include <windows.h>

import index;

import <filesystem>;
import <fstream>;
using std::ifstream;
using std::string;
using nlohmann::json;

uint8_t code[] =
{
	0x8B, 5, 0xC0, 0x9E, 0x6A, 0,
	0xC6, 0x80, 0x8E, 8, 0, 0, 0,

	0x68, 0, 0, 0, 0,
	0xFF, 0x15, 0x50, 0x21, 0x65, 0,

	0x85, 0xC0,
	0x75, 9,

	0x6A, 0xFF,
	0xB8, 0x92, 0xDD, 0x61, 0,
	0xFF, 0xD0
};

std::filesystem::path GetMatchCorePath()
{
	std::wstring launcher_path(MAX_PATH, L'\0');
	for (;;)
	{
		const auto capacity = static_cast<DWORD>(launcher_path.size());
		const DWORD length = ::GetModuleFileNameW(nullptr, launcher_path.data(), capacity);
		if (length == 0)
			return {};
		if (length < capacity)
		{
			launcher_path.resize(length);
			return std::filesystem::path{launcher_path}.parent_path() / L"MatchCore.dll";
		}
		launcher_path.resize(launcher_path.size() * 2);
	}
}

void ReportDllError(const wchar_t* message, const std::filesystem::path& path)
{
	std::fwprintf(stderr, L"%ls: %ls\n", message, path.c_str());
}

std::wstring Utf8ToWide(const string& value)
{
	const int size = ::MultiByteToWideChar(CP_UTF8, 0, value.data(), static_cast<int>(value.size()), nullptr, 0);
	std::wstring result(size, L'\0');
	::MultiByteToWideChar(CP_UTF8, 0, value.data(), static_cast<int>(value.size()), result.data(), size);
	return result;
}

bool DistributeScript(const std::filesystem::path& source_path, const string& venv)
{
	const auto output_path = std::filesystem::path{Utf8ToWide(venv)} / "MatchConfig.lua";
	std::error_code error;
	if (std::filesystem::equivalent(source_path, output_path, error))
		return true;
	error.clear();
	if (std::filesystem::copy_file(source_path, output_path, std::filesystem::copy_options::overwrite_existing, error))
		return true;

	std::printf("Failed to copy script: %s\n", venv.c_str());
	return false;
}

int main(int argc, char* argv[])
{
	const auto dll_path = GetMatchCorePath();
	if (dll_path.empty())
	{
		std::fprintf(stderr, "Failed to determine the location of AutoTest-Setup.exe.\n");
		return 1;
	}

	std::error_code dll_error;
	if (!std::filesystem::is_regular_file(dll_path, dll_error))
	{
		ReportDllError(L"MatchCore.dll is missing or inaccessible", dll_path);
		return 1;
	}
	const auto dll_path_bytes = (dll_path.native().size() + 1) * sizeof(wchar_t);

	std::ifstream config{"file.json"};
	json j;
	config >> j;

	const bool should_distribute_script = j.contains("script");
	std::filesystem::path script_path;
	if (should_distribute_script)
		script_path = std::filesystem::path{Utf8ToWide(j.at("script").get_ref<const string&>())};

	for (uint8_t idx = 0; string str : j.at("venv"))
	{
		idx++;
		if (should_distribute_script && !DistributeScript(script_path, str))
			return 1;

		uint32_t pid = ProcessOpener::OpenByFilePath(Utf8ToWide(str).c_str(), L"PlantsVsZombies.exe");

		PVZ::InitPVZNoLock(pid);
		PVZ::Memory::immediateExecute = true;

		const int dll_path_address = PVZ::Memory::AllocMemoryUnsafe(0, static_cast<int>(dll_path_bytes));
		if (dll_path_address == 0 ||
			!PVZ::Memory::WriteArrayUnsafe(dll_path_address, dll_path.c_str(), dll_path_bytes))
		{
			if (dll_path_address != 0)
				PVZ::Memory::FreeMemory(dll_path_address);
			PVZ::QuitPVZ();
			ReportDllError(L"Failed to pass the DLL path to PVZ", dll_path);
			return 1;
		}

		code[12] = idx;
		std::memcpy(code + 14, &dll_path_address, sizeof(dll_path_address));
		Injector inj(0x5513B5, 6, code, sizeof(code));

		PVZ::QuitPVZ();
	}
	std::system("pause");
	return 0;
}
