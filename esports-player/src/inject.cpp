// Usage: inject.exe <pid> <full path to dll>
#include <windows.h>
#include <cstdio>
#include <cwchar>

int wmain(int argc, wchar_t** argv) {
    if (argc != 3) { fwprintf(stderr, L"usage: inject <pid> <dll>\n"); return 2; }
    DWORD pid = wcstoul(argv[1], nullptr, 10);
    const wchar_t* dll = argv[2];
    size_t bytes = (wcslen(dll) + 1) * sizeof(wchar_t);
    HANDLE p = OpenProcess(PROCESS_CREATE_THREAD | PROCESS_QUERY_INFORMATION | PROCESS_VM_OPERATION | PROCESS_VM_WRITE | PROCESS_VM_READ, FALSE, pid);
    if (!p) { fwprintf(stderr, L"OpenProcess failed %lu\n", GetLastError()); return 1; }
    void* mem = VirtualAllocEx(p, nullptr, bytes, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
    if (!mem || !WriteProcessMemory(p, mem, dll, bytes, nullptr)) { fwprintf(stderr, L"write failed %lu\n", GetLastError()); return 1; }
    auto load = reinterpret_cast<LPTHREAD_START_ROUTINE>(reinterpret_cast<void*>(GetProcAddress(GetModuleHandleW(L"kernel32.dll"), "LoadLibraryW")));
    HANDLE t = CreateRemoteThread(p, nullptr, 0, load, mem, 0, nullptr);
    if (!t) { fwprintf(stderr, L"CreateRemoteThread failed %lu\n", GetLastError()); return 1; }
    WaitForSingleObject(t, 10000);
    DWORD code = 0; GetExitCodeThread(t, &code);
    wprintf(L"LoadLibraryW returned 0x%08lx\n", code);
    VirtualFreeEx(p, mem, 0, MEM_RELEASE);
    CloseHandle(t);
    CloseHandle(p);
    return code ? 0 : 1;
}
