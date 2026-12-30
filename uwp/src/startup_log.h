#pragma once
// Records how far startup got in LocalState\startup.log. It is separate from the main log because it must work
// before graphics and the protocol library are ready, and from inside a crash. Plain Win32 calls, no locks.
#include <windows.h>
#include <winrt/base.h>
#include <cstdio>
#include <exception>
#include <string>

extern "C" IMAGE_DOS_HEADER __ImageBase; // provided by the linker

namespace startup_log
{
inline HANDLE file = INVALID_HANDLE_VALUE;

inline void mark(const char *text)
{
	if(file == INVALID_HANDLE_VALUE)
		return;
	char line[512];
	const int n = snprintf(line, sizeof(line), "%llu %s\r\n", static_cast<unsigned long long>(GetTickCount64()), text);
	DWORD written;
	if(n > 0)
		WriteFile(file, line, n < int(sizeof(line)) ? DWORD(n) : DWORD(sizeof(line) - 1), &written, nullptr);
	FlushFileBuffers(file);
}

inline LONG WINAPI on_crash(EXCEPTION_POINTERS *info)
{
	const auto *record = info->ExceptionRecord;
	const auto base = reinterpret_cast<ULONG_PTR>(&__ImageBase);
	char text[256];
	snprintf(text, sizeof(text), "CRASH code 0x%08lX at %p, exe base %p, info %p %p", record->ExceptionCode,
			record->ExceptionAddress, reinterpret_cast<void *>(base),
			reinterpret_cast<void *>(record->NumberParameters > 0 ? record->ExceptionInformation[0] : 0),
			reinterpret_cast<void *>(record->NumberParameters > 1 ? record->ExceptionInformation[1] : 0));
	mark(text);
	// Addresses on the stack that point into the exe show which of our functions was running.
	const auto *nt = reinterpret_cast<const IMAGE_NT_HEADERS *>(base + reinterpret_cast<const IMAGE_DOS_HEADER *>(base)->e_lfanew);
	const ULONG_PTR end = base + nt->OptionalHeader.SizeOfImage;
	const auto *stack = reinterpret_cast<const ULONG_PTR *>(info->ContextRecord->Rsp);
	const auto *stack_end = reinterpret_cast<const ULONG_PTR *>(reinterpret_cast<const NT_TIB *>(NtCurrentTeb())->StackBase);
	for(int found = 0; stack < stack_end && found < 24; stack++)
		if(*stack >= base && *stack < end)
		{
			snprintf(text, sizeof(text), "  stack: exe+0x%llX", static_cast<unsigned long long>(*stack - base));
			mark(text);
			found++;
		}
	return EXCEPTION_CONTINUE_SEARCH;
}

inline void open(const std::wstring &folder)
{
	file = CreateFile2((folder + L"\\startup.log").c_str(), GENERIC_WRITE, FILE_SHARE_READ, CREATE_ALWAYS, nullptr);
	SetUnhandledExceptionFilter(on_crash);
}

// Runs one startup phase and records any error before passing it on.
template<typename F> void phase(const char *name, F &&run)
{
	mark(name);
	try { run(); }
	catch(winrt::hresult_error const &e)
	{
		char text[400];
		snprintf(text, sizeof(text), "FAILED %s: 0x%08X %s", name, static_cast<unsigned>(e.code().value),
				winrt::to_string(e.message()).c_str());
		mark(text);
		throw;
	}
	catch(std::exception const &e)
	{
		char text[400];
		snprintf(text, sizeof(text), "FAILED %s: %s", name, e.what());
		mark(text);
		throw;
	}
}
}
