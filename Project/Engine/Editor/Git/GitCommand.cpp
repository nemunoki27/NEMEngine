#include "GitCommand.h"

//============================================================================
//	include
//============================================================================
#include <Engine/Core/Foundation/Utility/Algorithm/PathUtility.h>
#include <Engine/Core/Foundation/Utility/Algorithm/UTFConversion.h>

// c++
#include <algorithm>
#include <cwchar>
#include <sstream>
#include <stdexcept>
#include <thread>
#include <Windows.h>

namespace {

	thread_local std::stop_token workerStop;

	bool CanInterrupt(const std::vector<std::string>& args) {
		for (const auto& arg : args) {
			if (arg.starts_with('-')) continue;
			return arg == "clone" || arg == "fetch" || arg == "push" || arg == "ls-remote" ||
				arg == "diff" || arg == "status" || arg == "log" || arg == "show" || arg == "cat-file";
		}
		return false;
	}

	struct Handle {
		HANDLE value = nullptr;
		Handle() = default;
		Handle(const Handle&) = delete;
		Handle& operator=(const Handle&) = delete;
		~Handle() { Close(); }
		void Close() {
			if (value) ::CloseHandle(value);
			value = nullptr;
		}
	};

	struct Pipe {
		Handle read;
		Handle write;
		bool Open(bool childReads) {
			SECURITY_ATTRIBUTES security{sizeof(security), nullptr, TRUE};
			return ::CreatePipe(&read.value, &write.value, &security, 0) &&
				::SetHandleInformation(childReads ? write.value : read.value, HANDLE_FLAG_INHERIT, 0);
		}
	};

	std::filesystem::path FindGit() {
		std::wistringstream paths(Engine::Algorithm::GetEnvironmentPath(L"PATH").wstring());
		std::wstring entry;
		while (std::getline(paths, entry, L';')) {
			if (entry.size() >= 2 && entry.front() == L'"' && entry.back() == L'"')
				entry = entry.substr(1, entry.size() - 2);
			const std::filesystem::path directory(entry);
			std::error_code error;
			if (directory.is_absolute() && std::filesystem::is_regular_file(directory / L"git.exe", error))
				return directory / L"git.exe";
		}
		return {};
	}

	void AppendArgument(std::wstring& command, std::wstring_view value) {
		command += L" \"";
		size_t slashes = 0;
		for (const wchar_t c : value) {
			if (c == L'\\') { ++slashes; continue; }
			command.append(c == L'"' ? 2 * slashes + 1 : slashes, L'\\');
			command += c;
			slashes = 0;
		}
		command.append(2 * slashes, L'\\');
		command += L'"';
	}

	bool ReadOutput(HANDLE pipe, std::string& output) {
		constexpr size_t kMaxBytes = 64u * 1024u * 1024u;
		char buffer[16384];
		DWORD count = 0;
		bool complete = true;
		while (::ReadFile(pipe, buffer, sizeof(buffer), &count, nullptr) && count) {
			if (count <= kMaxBytes - output.size()) output.append(buffer, count);
			else complete = false;
		}
		return complete && ::GetLastError() == ERROR_BROKEN_PIPE;
	}

	struct AttributeList {
		std::vector<unsigned char> storage;
		LPPROC_THREAD_ATTRIBUTE_LIST list = nullptr;
		bool Open(HANDLE (&handles)[3]) {
			SIZE_T size = 0;
			::InitializeProcThreadAttributeList(nullptr, 1, 0, &size);
			storage.resize(size);
			auto ptr = reinterpret_cast<LPPROC_THREAD_ATTRIBUTE_LIST>(storage.data());
			if (!::InitializeProcThreadAttributeList(ptr, 1, 0, &size)) return false;
			list = ptr;
			return ::UpdateProcThreadAttribute(list, 0, PROC_THREAD_ATTRIBUTE_HANDLE_LIST,
				handles, sizeof(handles), nullptr, nullptr) != FALSE;
		}
		~AttributeList() { if (list) ::DeleteProcThreadAttributeList(list); }
	};

	std::vector<wchar_t> GitEnvironment() {
		// 親のGitプロセスが選んだ作業ツリーやindexを子へ持ち込まない
		constexpr const wchar_t* overrides[] = {L"GIT_DIR", L"GIT_COMMON_DIR", L"GIT_WORK_TREE", L"GIT_INDEX_FILE",
			L"GIT_OBJECT_DIRECTORY", L"GIT_ALTERNATE_OBJECT_DIRECTORIES", L"GIT_PREFIX", L"GIT_TERMINAL_PROMPT", L"GIT_EDITOR"};
		std::vector<std::wstring> entries;
		auto* environment = ::GetEnvironmentStringsW();
		if (!environment) throw std::runtime_error("Could not read the process environment.");
		for (auto* item = environment; *item; item += std::wcslen(item) + 1) {
			const auto end = std::wcschr(item, L'=');
			const std::wstring key(item, end ? static_cast<size_t>(end - item) : std::wcslen(item));
			if (std::none_of(std::begin(overrides), std::end(overrides), [&](const wchar_t* name) {
				return _wcsicmp(name, key.c_str()) == 0;
			})) entries.emplace_back(item);
		}
		::FreeEnvironmentStringsW(environment);
		entries.emplace_back(L"GIT_TERMINAL_PROMPT=0");
		entries.emplace_back(L"GIT_EDITOR=true");
		std::sort(entries.begin(), entries.end(), [](const auto& a, const auto& b) {
			return _wcsicmp(a.c_str(), b.c_str()) < 0;
		});
		std::vector<wchar_t> block;
		for (const auto& entry : entries) block.insert(block.end(), entry.c_str(), entry.c_str() + entry.size() + 1);
		block.push_back(0);
		return block;
	}
}

void Engine::GitCommand::SetStopToken(std::stop_token token) {
	workerStop = std::move(token);
}

Engine::GitResult Engine::GitCommand::Run(const std::filesystem::path& directory,
	const std::vector<std::string>& args, const std::string& input) try {

	if (workerStop.stop_requested()) return {-1, {}, "Git operation cancelled."};
	const auto git = FindGit();
	if (git.empty()) return {-1, {}, "Git for Windows was not found on PATH."};
	std::wstring command = L"\"" + git.wstring() +
		L"\" --no-pager --no-optional-locks --literal-pathspecs -c core.editor=true -c core.quotepath=false";
	for (const auto& argument : args) {
		if (argument.find('\0') != std::string::npos) return {-1, {}, "Invalid Git argument."};
		AppendArgument(command, Algorithm::ConvertStringStrict(argument));
	}

	Pipe in, out, err;
	if (!in.Open(true) || !out.Open(false) || !err.Open(false)) return {-1, {}, "Could not open Git pipes."};
	HANDLE childHandles[]{in.read.value, out.write.value, err.write.value};
	AttributeList attributes;
	if (!attributes.Open(childHandles)) return {-1, {}, "Could not prepare Git handles."};
	STARTUPINFOEXW startup{};
	startup.StartupInfo.cb = sizeof(startup);
	startup.StartupInfo.dwFlags = STARTF_USESTDHANDLES;
	startup.StartupInfo.hStdInput = in.read.value;
	startup.StartupInfo.hStdOutput = out.write.value;
	startup.StartupInfo.hStdError = err.write.value;
	startup.lpAttributeList = attributes.list;
	PROCESS_INFORMATION child{};
	auto environment = GitEnvironment();
	Handle job;
	if (workerStop.stop_possible() && CanInterrupt(args)) {
		job.value = ::CreateJobObjectW(nullptr, nullptr);
		if (!job.value) return {-1, {}, "Could not prepare the Git process group."};
	}
	if (!::CreateProcessW(git.c_str(), command.data(), nullptr, nullptr, TRUE,
		CREATE_NO_WINDOW | CREATE_SUSPENDED | EXTENDED_STARTUPINFO_PRESENT | CREATE_UNICODE_ENVIRONMENT, environment.data(),
		directory.c_str(), &startup.StartupInfo, &child))
		return {-1, {}, "Could not start Git (Windows error " + std::to_string(::GetLastError()) + ")."};
	Handle process;
	process.value = child.hProcess;
	if (job.value && !::AssignProcessToJobObject(job.value, process.value)) {
		::TerminateProcess(process.value, 1);
		::CloseHandle(child.hThread);
		return {-1, {}, "Could not attach Git to its process group."};
	}
	std::stop_callback cancel(workerStop, [&] { if (job.value) ::TerminateJobObject(job.value, 1); });
	::ResumeThread(child.hThread);
	::CloseHandle(child.hThread);
	in.read.Close();
	out.write.Close();
	err.write.Close();

	GitResult result;
	bool readOut = false, readErr = false;
	std::jthread stdoutReader([&] { readOut = ReadOutput(out.read.value, result.output); });
	std::jthread stderrReader([&] { readErr = ReadOutput(err.read.value, result.error); });
	size_t offset = 0;
	while (offset < input.size()) {
		DWORD written = 0;
		const DWORD size = static_cast<DWORD>((std::min)(input.size() - offset, size_t{65536}));
		if (!::WriteFile(in.write.value, input.data() + offset, size, &written, nullptr) || !written) break;
		offset += written;
	}
	in.write.Close();
	::WaitForSingleObject(process.value, INFINITE);
	stdoutReader.join();
	stderrReader.join();
	DWORD code = 0;
	if (::GetExitCodeProcess(process.value, &code)) result.exitCode = static_cast<int>(code);
	if (!readOut || !readErr || (offset != input.size() && result.exitCode == 0)) {
		result.exitCode = -1;
		result.error += "\nGit I/O was incomplete or exceeded 64 MiB.";
	}
	return result;
} catch (const std::exception& error) {
	return {-1, {}, error.what()};
}
