// Temporary: which arrangement of this system keeps a program off every network, its own loopback included.
#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
#include <winternl.h>
#include <userenv.h>
#include <sddl.h>
#include <aclapi.h>
#include <cstdio>
#include <string>
#include <vector>
#pragma comment(lib, "ws2_32.lib")
#pragma comment(lib, "userenv.lib")
#pragma comment(lib, "advapi32.lib")

static const char* tag_of = "out";
static void say(const std::string& what, const std::string& answer) {
    std::printf("%s| %-52s = %s\n", tag_of, what.c_str(), answer.c_str());
    std::fflush(stdout);
}
static std::string hex(long v) { char t[32]; std::snprintf(t, sizeof t, "%08lx", static_cast<unsigned long>(v)); return t; }

using open_fn = NTSTATUS(NTAPI*)(PHANDLE, ACCESS_MASK, POBJECT_ATTRIBUTES, PIO_STATUS_BLOCK, PLARGE_INTEGER, ULONG, ULONG, ULONG, ULONG, PVOID, ULONG);
static std::string device(const wchar_t* name, ACCESS_MASK access, HANDLE* out = nullptr) {
    auto create = reinterpret_cast<open_fn>(reinterpret_cast<void*>(GetProcAddress(GetModuleHandleW(L"ntdll.dll"), "NtCreateFile")));
    UNICODE_STRING u{ static_cast<USHORT>(wcslen(name) * 2), static_cast<USHORT>(wcslen(name) * 2), const_cast<wchar_t*>(name) };
    OBJECT_ATTRIBUTES a{};
    InitializeObjectAttributes(&a, &u, OBJ_CASE_INSENSITIVE, nullptr, nullptr);
    IO_STATUS_BLOCK s{};
    HANDLE h = nullptr;
    const NTSTATUS r = create(&h, access, &a, &s, nullptr, 0, FILE_SHARE_READ | FILE_SHARE_WRITE, 1 /* FILE_OPEN */, 0, nullptr, 0);
    if (r >= 0 && out) *out = h; else if (r >= 0) CloseHandle(h);
    return r >= 0 ? "opened" : "no (" + hex(r) + ")";
}

static std::string tcp(int family) {
    SOCKET l = socket(family, SOCK_STREAM, 0);
    if (l == INVALID_SOCKET) return "socket no (" + std::to_string(WSAGetLastError()) + ")";
    sockaddr_in6 a6{}; sockaddr_in a4{};
    a6.sin6_family = AF_INET6; a6.sin6_addr = in6addr_loopback;
    a4.sin_family = AF_INET; a4.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    sockaddr* a = family == AF_INET ? reinterpret_cast<sockaddr*>(&a4) : reinterpret_cast<sockaddr*>(&a6);
    int n = family == AF_INET ? sizeof a4 : sizeof a6;
    std::string out;
    if (bind(l, a, n)) out = "bind no (" + std::to_string(WSAGetLastError()) + ")";
    else if (listen(l, 1)) out = "listen no (" + std::to_string(WSAGetLastError()) + ")";
    else {
        getsockname(l, a, &n);
        SOCKET c = socket(family, SOCK_STREAM, 0);
        u_long nb = 1; ioctlsocket(c, FIONBIO, &nb);
        connect(c, a, n);
        fd_set w; FD_ZERO(&w); FD_SET(c, &w);
        timeval t{ 3, 0 };
        out = select(0, nullptr, &w, nullptr, &t) == 1 ? "listens and is reached" : "listens, not reached";
        closesocket(c);
    }
    closesocket(l);
    return out;
}
static std::string udp() {
    SOCKET s = socket(AF_INET, SOCK_DGRAM, 0);
    if (s == INVALID_SOCKET) return "socket no (" + std::to_string(WSAGetLastError()) + ")";
    sockaddr_in a{}; a.sin_family = AF_INET; a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    std::string out;
    if (bind(s, reinterpret_cast<sockaddr*>(&a), sizeof a)) out = "bind no (" + std::to_string(WSAGetLastError()) + ")";
    else {
        int n = sizeof a; getsockname(s, reinterpret_cast<sockaddr*>(&a), &n);
        out = sendto(s, "x", 1, 0, reinterpret_cast<sockaddr*>(&a), n) == 1 ? "binds and sends" : "binds, send no (" + std::to_string(WSAGetLastError()) + ")";
    }
    closesocket(s);
    return out;
}
static std::string run(std::wstring line) {
    STARTUPINFOW si{}; si.cb = sizeof si;
    PROCESS_INFORMATION pi{};
    if (!CreateProcessW(nullptr, line.data(), nullptr, nullptr, TRUE, 0, nullptr, nullptr, &si, &pi)) return "not started (" + std::to_string(GetLastError()) + ")";
    DWORD code = 1;
    if (WaitForSingleObject(pi.hProcess, 30000) != WAIT_OBJECT_0) TerminateProcess(pi.hProcess, 99);
    GetExitCodeProcess(pi.hProcess, &code);
    return "exit " + hex(static_cast<long>(code));
}

static int inner(int argc, wchar_t** argv) {
    static char tag[64];
    WideCharToMultiByte(CP_UTF8, 0, argv[2], -1, tag, sizeof tag, nullptr, nullptr);
    tag_of = tag;
    say("\\Device\\Afd\\probe, to wait on", device(L"\\Device\\Afd\\probe", SYNCHRONIZE));
    say("\\Device\\Afd\\Endpoint, to read and write", device(L"\\Device\\Afd\\Endpoint", SYNCHRONIZE | GENERIC_READ | GENERIC_WRITE));
    say("\\Device\\Tcp", device(L"\\Device\\Tcp", SYNCHRONIZE | GENERIC_READ));
    say("\\Device\\Nsi", device(L"\\Device\\Nsi", SYNCHRONIZE | GENERIC_READ));
    WSADATA data{};
    const int started = WSAStartup(MAKEWORD(2, 2), &data);
    say("WSAStartup", std::to_string(started));
    say("TCP on 127.0.0.1", tcp(AF_INET));
    say("TCP on ::1", tcp(AF_INET6));
    say("UDP on 127.0.0.1", udp());
    say("cmd", run(L"cmd.exe /c exit 7"));
    say("cmd that writes a file", run(L"cmd.exe /c echo x> made-" + std::wstring(argv[2])));
    say("powershell", run(L"powershell.exe -NoProfile -Command \"exit 7\""));
    say("python", run(L"python.exe -c \"import sys;sys.exit(7)\""));
    say("a file granted", GetFileAttributesW(L"granted") != INVALID_FILE_ATTRIBUTES ? "seen" : "no (" + std::to_string(GetLastError()) + ")");
    HANDLE f = CreateFileW(L"granted", GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr);
    say("a file granted, read", f != INVALID_HANDLE_VALUE ? "yes" : "no (" + std::to_string(GetLastError()) + ")");
    HANDLE r = nullptr, w = nullptr;
    say("a pipe", CreatePipe(&r, &w, nullptr, 0) ? "yes" : "no (" + std::to_string(GetLastError()) + ")");
    HANDLE m = CreateFileMappingW(INVALID_HANDLE_VALUE, nullptr, PAGE_READWRITE, 0, 4096, nullptr);
    say("memory without a name", m ? "yes" : "no (" + std::to_string(GetLastError()) + ")");
    wchar_t temp[512]{}; GetTempPathW(512, temp);
    char t8[1024]{}; WideCharToMultiByte(CP_UTF8, 0, temp, -1, t8, sizeof t8, nullptr, nullptr);
    say("temporary directory", t8);
    HANDLE made = CreateFileW((std::wstring(temp) + L"okw-probe").c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_FLAG_DELETE_ON_CLOSE, nullptr);
    say("a temporary file", made != INVALID_HANDLE_VALUE ? "yes" : "no (" + std::to_string(GetLastError()) + ")");
    return 7;
}

struct how { const wchar_t* tag; bool less; std::vector<const wchar_t*> capabilities; int restricted; };

static void start(PSID sid, const wchar_t* self, const how& h) {
    std::vector<SID_AND_ATTRIBUTES> caps;
    for (const wchar_t* c : h.capabilities) {
        PSID got = nullptr;
        if (c[0] == L'S') ConvertStringSidToSidW(c, &got);
        else {   // a capability by its name
            using derive_fn = BOOL(WINAPI*)(LPCWSTR, PSID**, DWORD*, PSID**, DWORD*);
            auto derive = reinterpret_cast<derive_fn>(reinterpret_cast<void*>(GetProcAddress(LoadLibraryW(L"kernelbase.dll"), "DeriveCapabilitySidsFromName")));
            PSID *groups = nullptr, *own = nullptr; DWORD ng = 0, no = 0;
            if (derive && derive(c, &groups, &ng, &own, &no) && no) got = own[0];
        }
        if (got) caps.push_back({ got, SE_GROUP_ENABLED });
    }
    SECURITY_CAPABILITIES sc{ sid, caps.data(), static_cast<DWORD>(caps.size()), 0 };
    SIZE_T size = 0;
    InitializeProcThreadAttributeList(nullptr, 2, 0, &size);
    std::vector<char> room(size);
    auto* list = reinterpret_cast<LPPROC_THREAD_ATTRIBUTE_LIST>(room.data());
    InitializeProcThreadAttributeList(list, 2, 0, &size);
    UpdateProcThreadAttribute(list, 0, PROC_THREAD_ATTRIBUTE_SECURITY_CAPABILITIES, &sc, sizeof sc, nullptr, nullptr);
    DWORD opt_out = PROCESS_CREATION_ALL_APPLICATION_PACKAGES_OPT_OUT;
    if (h.less) UpdateProcThreadAttribute(list, 0, PROC_THREAD_ATTRIBUTE_ALL_APPLICATION_PACKAGES_POLICY, &opt_out, sizeof opt_out, nullptr, nullptr);
    STARTUPINFOEXW si{};
    si.StartupInfo.cb = sizeof si;
    si.lpAttributeList = list;
    si.StartupInfo.dwFlags = STARTF_USESTDHANDLES;
    si.StartupInfo.hStdOutput = GetStdHandle(STD_OUTPUT_HANDLE);
    si.StartupInfo.hStdError = GetStdHandle(STD_ERROR_HANDLE);
    SetHandleInformation(si.StartupInfo.hStdOutput, HANDLE_FLAG_INHERIT, HANDLE_FLAG_INHERIT);
    SetHandleInformation(si.StartupInfo.hStdError, HANDLE_FLAG_INHERIT, HANDLE_FLAG_INHERIT);
    std::wstring line = std::wstring(L"\"") + self + L"\" inner " + h.tag;
    PROCESS_INFORMATION pi{};
    char tag[64]{}; WideCharToMultiByte(CP_UTF8, 0, h.tag, -1, tag, sizeof tag, nullptr, nullptr);
    BOOL ok;
    if (h.restricted == 0) {
        ok = CreateProcessW(self, line.data(), nullptr, nullptr, TRUE, EXTENDED_STARTUPINFO_PRESENT, nullptr, nullptr, &si.StartupInfo, &pi);
    } else {
        HANDLE mine = nullptr, made = nullptr;
        OpenProcessToken(GetCurrentProcess(), TOKEN_ALL_ACCESS, &mine);
        std::vector<SID_AND_ATTRIBUTES> only;
        auto add = [&](const wchar_t* s) { PSID p = nullptr; if (ConvertStringSidToSidW(s, &p)) only.push_back({ p, 0 }); };
        alignas(8) static unsigned char user[256]; DWORD got = 0;
        GetTokenInformation(mine, TokenUser, user, sizeof user, &got);
        only.push_back({ reinterpret_cast<TOKEN_USER*>(user)->User.Sid, 0 });
        add(L"S-1-5-32-545");                     // Users
        add(L"S-1-5-11");                         // authenticated
        if (h.restricted >= 2) add(L"S-1-5-12");  // RESTRICTED
        alignas(8) static unsigned char groups[8192];
        GetTokenInformation(mine, TokenGroups, groups, sizeof groups, &got);
        auto* g = reinterpret_cast<TOKEN_GROUPS*>(groups);
        for (DWORD i = 0; i < g->GroupCount; ++i)
            if ((g->Groups[i].Attributes & SE_GROUP_LOGON_ID) == SE_GROUP_LOGON_ID) only.push_back({ g->Groups[i].Sid, 0 });
        only.push_back({ sid, 0 });
        if (!CreateRestrictedToken(mine, 0, 0, nullptr, 0, nullptr, static_cast<DWORD>(only.size()), only.data(), &made))
            say(std::string(tag) + ": a restricted token", std::to_string(GetLastError()));
        ok = CreateProcessAsUserW(made, self, line.data(), nullptr, nullptr, TRUE, EXTENDED_STARTUPINFO_PRESENT, nullptr, nullptr, &si.StartupInfo, &pi);
    }
    if (!ok) { say(std::string(tag) + ": started", "no (" + std::to_string(GetLastError()) + ")"); return; }
    if (WaitForSingleObject(pi.hProcess, 120000) != WAIT_OBJECT_0) TerminateProcess(pi.hProcess, 99);
    DWORD code = 0;
    GetExitCodeProcess(pi.hProcess, &code);
    say(std::string(tag) + ": ended", hex(static_cast<long>(code)));
}

int wmain(int argc, wchar_t** argv) {
    if (argc > 2 && std::wstring(argv[1]) == L"inner") return inner(argc, argv);
    // The device's own list.
    HANDLE afd = nullptr;
    say("\\Device\\Afd for its list", device(L"\\Device\\Afd\\probe", READ_CONTROL, &afd));
    if (afd) {
        PSECURITY_DESCRIPTOR sd = nullptr;
        if (GetSecurityInfo(afd, SE_KERNEL_OBJECT, DACL_SECURITY_INFORMATION | LABEL_SECURITY_INFORMATION, nullptr, nullptr, nullptr, nullptr, &sd) == 0) {
            wchar_t* text = nullptr;
            ConvertSecurityDescriptorToStringSecurityDescriptorW(sd, SDDL_REVISION_1, DACL_SECURITY_INFORMATION | LABEL_SECURITY_INFORMATION, &text, nullptr);
            std::wprintf(L"out| the list of \\Device\\Afd = %ls\n", text ? text : L"?");
        }
    }
    PSID sid = nullptr;
    const wchar_t* name = L"openkal.probe.net";
    DeleteAppContainerProfile(name);
    const HRESULT r = CreateAppContainerProfile(name, name, L"a probe", nullptr, 0, &sid);
    say("a profile", hex(r));
    wchar_t* text = nullptr;
    ConvertSidToStringSidW(sid, &text);
    wchar_t self[MAX_PATH]{}, here[MAX_PATH]{};
    GetModuleFileNameW(nullptr, self, MAX_PATH);
    GetCurrentDirectoryW(MAX_PATH, here);
    FILE* f = nullptr; _wfopen_s(&f, L"granted", L"w"); if (f) std::fclose(f);
    std::wstring line = std::wstring(L"icacls \"") + here + L"\" /grant *" + text + L":(OI)(CI)M >nul";
    _wsystem(line.c_str());
    for (const how& h : { how{ L"container", false, {}, 0 },
                          how{ L"less", true, {}, 0 },
                          how{ L"less+registry", true, { L"registryRead" }, 0 },
                          how{ L"less+registry+com", true, { L"registryRead", L"lpacCom" }, 0 },
                          how{ L"restricted", false, {}, 1 },
                          how{ L"restricted+rc", false, {}, 2 } })
        start(sid, self, h);
    DeleteAppContainerProfile(name);
    return 0;
}
