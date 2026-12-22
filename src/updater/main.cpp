// BnnyUpdater: silent auto-updater for BnnyMenu.
//
// Manifest (ASCII INI, fetched over WinHTTP):
//   version=<numeric dotted>
//   file=<relative name> sha256=<64 hex>
//
// Flow: fetch manifest -> numeric version compare against <root>/version.txt ->
// download each listed file to <root>/<name>.update -> verify SHA-256 (BCrypt) ->
// swap into place -> write version.txt -> best-effort cleanup of stale .old files.
//
// Exit codes: 0 for no update, offline, success and update-mode failures;
// --check returns 0 after printing the manifest version and 2 on manifest errors;
// 2 for invalid command-line usage.

#include <windows.h>
#include <winhttp.h>
#include <bcrypt.h>

#include <algorithm>
#include <array>
#include <cstdio>
#include <cwchar>
#include <filesystem>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>
#include <vector>

#ifndef NT_SUCCESS
#define NT_SUCCESS(Status) (((NTSTATUS)(Status)) >= 0)
#endif

namespace fs = std::filesystem;

namespace {

constexpr wchar_t kDefaultManifestUrl[] =
    L"https://github.com/Carson3245/BnnyMenu/releases/latest/download/latest.ini";
constexpr wchar_t kVersionFileName[] = L"version.txt";
constexpr wchar_t kVersionTempName[] = L"version.txt.tmp";

constexpr int kResolveTimeoutMs = 5000;
constexpr int kConnectTimeoutMs = 5000;
constexpr int kSendTimeoutMs = 15000;
constexpr int kReceiveTimeoutMs = 15000;

constexpr size_t kMaxManifestBytes = 4u * 1024u * 1024u;
constexpr uint64_t kMaxDownloadBytes = 1024ull * 1024ull * 1024ull;
constexpr size_t kIoBufferBytes = 64u * 1024u;

// ---------------------------------------------------------------------------
// text helpers
// ---------------------------------------------------------------------------

bool IsAsciiSpace(char c)
{
    return c == ' ' || c == '\t' || c == '\r' || c == '\n';
}

std::string Trim(std::string_view s)
{
    size_t begin = 0;
    size_t end = s.size();
    while (begin < end && IsAsciiSpace(s[begin])) ++begin;
    while (end > begin && IsAsciiSpace(s[end - 1])) --end;
    return std::string(s.substr(begin, end - begin));
}

std::string LowerAscii(std::string s)
{
    for (char& c : s)
    {
        if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
    }
    return s;
}

bool EqualsNoCase(std::string_view a, std::string_view b)
{
    if (a.size() != b.size()) return false;
    for (size_t i = 0; i < a.size(); ++i)
    {
        char ca = a[i];
        char cb = b[i];
        if (ca >= 'A' && ca <= 'Z') ca = static_cast<char>(ca - 'A' + 'a');
        if (cb >= 'A' && cb <= 'Z') cb = static_cast<char>(cb - 'A' + 'a');
        if (ca != cb) return false;
    }
    return true;
}

std::wstring Widen(const std::string& s)
{
    if (s.empty()) return std::wstring();
    UINT cp = CP_UTF8;
    DWORD flags = MB_ERR_INVALID_CHARS;
    int n = MultiByteToWideChar(cp, flags, s.data(), static_cast<int>(s.size()), nullptr, 0);
    if (n <= 0)
    {
        cp = CP_ACP;
        flags = 0;
        n = MultiByteToWideChar(cp, flags, s.data(), static_cast<int>(s.size()), nullptr, 0);
        if (n <= 0) return std::wstring();
    }
    std::wstring w(static_cast<size_t>(n), L'\0');
    MultiByteToWideChar(cp, flags, s.data(), static_cast<int>(s.size()), w.data(), n);
    return w;
}

std::string Narrow(const std::wstring& s)
{
    if (s.empty()) return std::string();
    const int n = WideCharToMultiByte(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), nullptr, 0, nullptr, nullptr);
    if (n <= 0) return std::string();
    std::string out(static_cast<size_t>(n), '\0');
    WideCharToMultiByte(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), out.data(), n, nullptr, nullptr);
    return out;
}

std::wstring Win32Error(const wchar_t* what, DWORD code)
{
    return std::wstring(what) + L" failed (win32 " + std::to_wstring(code) + L")";
}

std::wstring NtError(const wchar_t* what, LONG status)
{
    wchar_t code[24] = {};
    swprintf_s(code, L"0x%08lX", static_cast<unsigned long>(status));
    return std::wstring(what) + L" failed (ntstatus " + code + L")";
}

// ---------------------------------------------------------------------------
// version
// ---------------------------------------------------------------------------

struct Version
{
    std::vector<uint64_t> parts;
};

bool ParseVersion(std::string_view text, Version& out)
{
    out.parts.clear();
    if (text.empty() || text.size() > 64) return false;
    size_t start = 0;
    for (;;)
    {
        const size_t dot = text.find('.', start);
        const std::string_view segment =
            text.substr(start, dot == std::string_view::npos ? std::string_view::npos : dot - start);
        if (segment.empty() || segment.size() > 18) return false;
        uint64_t value = 0;
        for (char c : segment)
        {
            if (c < '0' || c > '9') return false;
            value = value * 10u + static_cast<uint64_t>(c - '0');
        }
        out.parts.push_back(value);
        if (out.parts.size() > 8) return false;
        if (dot == std::string_view::npos) break;
        start = dot + 1;
    }
    return !out.parts.empty();
}

int CompareVersions(const Version& a, const Version& b)
{
    const size_t count = (std::max)(a.parts.size(), b.parts.size());
    for (size_t i = 0; i < count; ++i)
    {
        const uint64_t av = i < a.parts.size() ? a.parts[i] : 0;
        const uint64_t bv = i < b.parts.size() ? b.parts[i] : 0;
        if (av != bv) return av < bv ? -1 : 1;
    }
    return 0;
}

std::wstring VersionToWide(const Version& v)
{
    std::wstring s;
    for (size_t i = 0; i < v.parts.size(); ++i)
    {
        if (i != 0) s.push_back(L'.');
        s += std::to_wstring(v.parts[i]);
    }
    return s;
}

// ---------------------------------------------------------------------------
// manifest
// ---------------------------------------------------------------------------

struct ManifestEntry
{
    std::string name;                    // manifest-relative name, as listed
    std::wstring rel;                    // backslash-separated wide relative path
    std::array<unsigned char, 32> sha256{};
};

struct Manifest
{
    std::string versionText;
    Version version;
    std::vector<ManifestEntry> entries;
};

int HexDigit(char c)
{
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

bool ParseSha256Hex(std::string_view hex, std::array<unsigned char, 32>& out)
{
    if (hex.size() != 64) return false;
    for (size_t i = 0; i < 32; ++i)
    {
        const int hi = HexDigit(hex[i * 2]);
        const int lo = HexDigit(hex[i * 2 + 1]);
        if (hi < 0 || lo < 0) return false;
        out[i] = static_cast<unsigned char>((hi << 4) | lo);
    }
    return true;
}

bool ValidateEntryName(const std::string& name, std::wstring& relOut, std::wstring& err)
{
    if (name.empty() || name.size() > 1024)
    {
        err = L"manifest: bad file name";
        return false;
    }
    for (unsigned char c : name)
    {
        if (c < 0x20 || c == 0x7F || c == '<' || c == '>' || c == ':' || c == '"' || c == '|' ||
            c == '?' || c == '*')
        {
            err = L"manifest: bad file name";
            return false;
        }
    }

    std::wstring rel;
    size_t start = 0;
    for (;;)
    {
        const size_t sep = name.find_first_of("/\\", start);
        const std::string_view component = std::string_view(name).substr(
            start, sep == std::string::npos ? std::string::npos : sep - start);
        if (component.empty() || component == "." || component == ".." || component.size() > 200)
        {
            err = L"manifest: bad file name";
            return false;
        }
        if (!rel.empty()) rel.push_back(L'\\');
        rel += Widen(std::string(component));
        if (sep == std::string::npos) break;
        start = sep + 1;
    }

    const size_t slash = rel.find_last_of(L'\\');
    const std::wstring leaf = (slash == std::wstring::npos) ? rel : rel.substr(slash + 1);
    if (_wcsicmp(leaf.c_str(), kVersionFileName) == 0 || _wcsicmp(leaf.c_str(), kVersionTempName) == 0)
    {
        err = L"manifest: reserved file name " + leaf;
        return false;
    }

    relOut = std::move(rel);
    return true;
}

bool ParseFileEntry(const std::string& value, ManifestEntry& out, std::wstring& err)
{
    std::vector<std::string> tokens;
    size_t i = 0;
    while (i < value.size())
    {
        while (i < value.size() && (value[i] == ' ' || value[i] == '\t')) ++i;
        const size_t start = i;
        while (i < value.size() && value[i] != ' ' && value[i] != '\t') ++i;
        if (i > start) tokens.emplace_back(value.substr(start, i - start));
    }
    if (tokens.empty())
    {
        err = L"manifest: empty file entry";
        return false;
    }

    out.name = tokens[0];
    bool haveHash = false;
    for (size_t t = 1; t < tokens.size(); ++t)
    {
        const std::string& token = tokens[t];
        const size_t eq = token.find('=');
        if (eq == std::string::npos) continue;
        if (!EqualsNoCase(std::string_view(token).substr(0, eq), "sha256")) continue;
        if (haveHash)
        {
            err = L"manifest: duplicate sha256 for " + Widen(out.name);
            return false;
        }
        if (!ParseSha256Hex(std::string_view(token).substr(eq + 1), out.sha256))
        {
            err = L"manifest: bad sha256 for " + Widen(out.name);
            return false;
        }
        haveHash = true;
    }
    if (!haveHash)
    {
        err = L"manifest: missing sha256 for " + Widen(out.name);
        return false;
    }
    return ValidateEntryName(out.name, out.rel, err);
}

bool ParseManifest(const std::string& body, Manifest& out, std::wstring& err)
{
    out = Manifest{};

    size_t pos = 0;
    if (body.size() >= 3 && static_cast<unsigned char>(body[0]) == 0xEF &&
        static_cast<unsigned char>(body[1]) == 0xBB && static_cast<unsigned char>(body[2]) == 0xBF)
    {
        pos = 3;
    }

    bool haveVersion = false;
    size_t lineNo = 0;
    while (pos < body.size())
    {
        const size_t nl = body.find('\n', pos);
        const std::string line = Trim(
            std::string_view(body).substr(pos, nl == std::string::npos ? std::string::npos : nl - pos));
        ++lineNo;
        pos = (nl == std::string::npos) ? body.size() : nl + 1;

        if (line.empty() || line[0] == '#' || line[0] == ';') continue;
        if (line.front() == '[' && line.back() == ']') continue;

        const size_t eq = line.find('=');
        if (eq == std::string::npos)
        {
            err = L"manifest: malformed line " + std::to_wstring(lineNo);
            return false;
        }
        const std::string key = LowerAscii(Trim(std::string_view(line).substr(0, eq)));
        const std::string value = Trim(std::string_view(line).substr(eq + 1));

        if (key == "version")
        {
            if (haveVersion) continue;
            if (!ParseVersion(value, out.version))
            {
                err = L"manifest: invalid version";
                return false;
            }
            out.versionText = value;
            haveVersion = true;
        }
        else if (key == "file")
        {
            ManifestEntry entry;
            if (!ParseFileEntry(value, entry, err)) return false;
            for (const ManifestEntry& prev : out.entries)
            {
                if (_wcsicmp(prev.rel.c_str(), entry.rel.c_str()) == 0)
                {
                    err = L"manifest: duplicate file " + entry.rel;
                    return false;
                }
            }
            out.entries.push_back(std::move(entry));
        }
    }

    if (!haveVersion)
    {
        err = L"manifest: missing version";
        return false;
    }
    return true;
}

// ---------------------------------------------------------------------------
// WinHTTP
// ---------------------------------------------------------------------------

class HttpSession
{
public:
    HttpSession()
    {
        handle_ = WinHttpOpen(L"BnnyUpdater/1.0", WINHTTP_ACCESS_TYPE_NO_PROXY, WINHTTP_NO_PROXY_NAME,
                              WINHTTP_NO_PROXY_BYPASS, 0);
        if (handle_ != nullptr)
        {
            WinHttpSetTimeouts(handle_, kResolveTimeoutMs, kConnectTimeoutMs, kSendTimeoutMs, kReceiveTimeoutMs);
        }
    }
    ~HttpSession()
    {
        if (handle_ != nullptr) WinHttpCloseHandle(handle_);
    }
    HttpSession(const HttpSession&) = delete;
    HttpSession& operator=(const HttpSession&) = delete;

    HINTERNET get() const { return handle_; }
    bool valid() const { return handle_ != nullptr; }

private:
    HINTERNET handle_ = nullptr;
};

struct ParsedUrl
{
    std::wstring host;
    std::wstring path;
    INTERNET_PORT port = 0;
    bool secure = false;
};

bool ParseUrl(const std::wstring& url, ParsedUrl& out)
{
    URL_COMPONENTS components{};
    components.dwStructSize = sizeof(components);
    wchar_t host[256] = {};
    wchar_t path[4096] = {};
    wchar_t extra[4096] = {};
    components.lpszHostName = host;
    components.dwHostNameLength = static_cast<DWORD>(_countof(host));
    components.lpszUrlPath = path;
    components.dwUrlPathLength = static_cast<DWORD>(_countof(path));
    components.lpszExtraInfo = extra;
    components.dwExtraInfoLength = static_cast<DWORD>(_countof(extra));

    if (!WinHttpCrackUrl(url.c_str(), static_cast<DWORD>(url.size()), 0, &components)) return false;
    if (components.nScheme != INTERNET_SCHEME_HTTP && components.nScheme != INTERNET_SCHEME_HTTPS) return false;
    if (components.dwHostNameLength == 0) return false;

    out.host.assign(components.lpszHostName, components.dwHostNameLength);
    out.path.assign(components.lpszUrlPath, components.dwUrlPathLength);
    if (components.dwExtraInfoLength > 0)
    {
        out.path.append(components.lpszExtraInfo, components.dwExtraInfoLength);
    }
    if (out.path.empty()) out.path = L"/";
    out.port = components.nPort;
    out.secure = (components.nScheme == INTERNET_SCHEME_HTTPS);
    return true;
}

struct HttpRequest
{
    HINTERNET connect = nullptr;
    HINTERNET request = nullptr;
    DWORD status = 0;

    HttpRequest() = default;
    HttpRequest(const HttpRequest&) = delete;
    HttpRequest& operator=(const HttpRequest&) = delete;
    ~HttpRequest()
    {
        if (request != nullptr) WinHttpCloseHandle(request);
        if (connect != nullptr) WinHttpCloseHandle(connect);
    }
};

bool OpenGet(HINTERNET session, const std::wstring& url, HttpRequest& out, std::wstring& err)
{
    ParsedUrl parsed;
    if (!ParseUrl(url, parsed))
    {
        err = L"invalid URL";
        return false;
    }

    out.connect = WinHttpConnect(session, parsed.host.c_str(), parsed.port, 0);
    if (out.connect == nullptr)
    {
        err = Win32Error(L"WinHttpConnect", GetLastError());
        return false;
    }

    const DWORD flags = WINHTTP_FLAG_REFRESH | (parsed.secure ? WINHTTP_FLAG_SECURE : 0);
    out.request = WinHttpOpenRequest(out.connect, L"GET", parsed.path.c_str(), nullptr, WINHTTP_NO_REFERER,
                                     WINHTTP_DEFAULT_ACCEPT_TYPES, flags);
    if (out.request == nullptr)
    {
        err = Win32Error(L"WinHttpOpenRequest", GetLastError());
        return false;
    }

    DWORD policy = WINHTTP_OPTION_REDIRECT_POLICY_ALWAYS;
    WinHttpSetOption(out.request, WINHTTP_OPTION_REDIRECT_POLICY, &policy, sizeof(policy));

    if (!WinHttpSendRequest(out.request, WINHTTP_NO_ADDITIONAL_HEADERS, 0, WINHTTP_NO_REQUEST_DATA, 0, 0, 0))
    {
        err = Win32Error(L"WinHttpSendRequest", GetLastError());
        return false;
    }
    if (!WinHttpReceiveResponse(out.request, nullptr))
    {
        err = Win32Error(L"WinHttpReceiveResponse", GetLastError());
        return false;
    }

    DWORD status = 0;
    DWORD statusSize = sizeof(status);
    if (!WinHttpQueryHeaders(out.request, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
                             WINHTTP_HEADER_NAME_BY_INDEX, &status, &statusSize, WINHTTP_NO_HEADER_INDEX))
    {
        err = Win32Error(L"WinHttpQueryHeaders", GetLastError());
        return false;
    }
    out.status = status;
    return true;
}

bool FetchManifest(HINTERNET session, const std::wstring& url, std::string& body, DWORD& statusOut,
                   std::wstring& err)
{
    body.clear();
    statusOut = 0;

    HttpRequest req;
    if (!OpenGet(session, url, req, err)) return false;
    statusOut = req.status;
    if (req.status != 200) return true;

    char buffer[16384];
    for (;;)
    {
        DWORD got = 0;
        if (!WinHttpReadData(req.request, buffer, static_cast<DWORD>(sizeof(buffer)), &got))
        {
            err = Win32Error(L"WinHttpReadData", GetLastError());
            return false;
        }
        if (got == 0) break;
        if (body.size() + got > kMaxManifestBytes)
        {
            err = L"manifest too large";
            return false;
        }
        body.append(buffer, got);
    }
    return true;
}

bool DownloadFile(HINTERNET session, const std::wstring& url, const fs::path& dest, std::wstring& err)
{
    HttpRequest req;
    if (!OpenGet(session, url, req, err)) return false;
    if (req.status != 200)
    {
        err = L"HTTP " + std::to_wstring(req.status);
        return false;
    }

    HANDLE file =
        CreateFileW(dest.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE)
    {
        err = Win32Error(L"CreateFile", GetLastError());
        return false;
    }

    bool ok = true;
    uint64_t total = 0;
    std::vector<char> buffer(kIoBufferBytes);
    for (;;)
    {
        DWORD got = 0;
        if (!WinHttpReadData(req.request, buffer.data(), static_cast<DWORD>(buffer.size()), &got))
        {
            err = Win32Error(L"WinHttpReadData", GetLastError());
            ok = false;
            break;
        }
        if (got == 0) break;
        total += got;
        if (total > kMaxDownloadBytes)
        {
            err = L"file exceeds size limit";
            ok = false;
            break;
        }
        DWORD written = 0;
        if (!WriteFile(file, buffer.data(), got, &written, nullptr))
        {
            err = Win32Error(L"WriteFile", GetLastError());
            ok = false;
            break;
        }
        if (written != got)
        {
            err = L"short write";
            ok = false;
            break;
        }
    }
    if (ok && !FlushFileBuffers(file))
    {
        err = Win32Error(L"FlushFileBuffers", GetLastError());
        ok = false;
    }
    CloseHandle(file);
    if (!ok) DeleteFileW(dest.c_str());
    return ok;
}

// ---------------------------------------------------------------------------
// files and hashing
// ---------------------------------------------------------------------------

bool HashFileSha256(const fs::path& path, std::array<unsigned char, 32>& digest, std::wstring& err)
{
    digest.fill(0);
    HANDLE file = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING,
                              FILE_FLAG_SEQUENTIAL_SCAN, nullptr);
    if (file == INVALID_HANDLE_VALUE)
    {
        err = Win32Error(L"CreateFile", GetLastError());
        return false;
    }

    BCRYPT_ALG_HANDLE alg = nullptr;
    BCRYPT_HASH_HANDLE hash = nullptr;
    std::vector<unsigned char> object;
    std::vector<unsigned char> buffer(kIoBufferBytes);
    bool ok = false;

    do
    {
        NTSTATUS status = BCryptOpenAlgorithmProvider(&alg, BCRYPT_SHA256_ALGORITHM, nullptr, 0);
        if (!NT_SUCCESS(status))
        {
            err = NtError(L"BCryptOpenAlgorithmProvider", status);
            break;
        }

        DWORD objectLength = 0;
        DWORD hashLength = 0;
        DWORD resultLength = 0;
        status = BCryptGetProperty(alg, BCRYPT_OBJECT_LENGTH, reinterpret_cast<PUCHAR>(&objectLength),
                                   sizeof(objectLength), &resultLength, 0);
        if (!NT_SUCCESS(status))
        {
            err = NtError(L"BCryptGetProperty", status);
            break;
        }
        status = BCryptGetProperty(alg, BCRYPT_HASH_LENGTH, reinterpret_cast<PUCHAR>(&hashLength),
                                   sizeof(hashLength), &resultLength, 0);
        if (!NT_SUCCESS(status))
        {
            err = NtError(L"BCryptGetProperty", status);
            break;
        }
        if (hashLength != 32u)
        {
            err = L"unexpected SHA-256 digest length";
            break;
        }

        object.resize(objectLength);
        status = BCryptCreateHash(alg, &hash, object.empty() ? nullptr : object.data(), objectLength, nullptr, 0, 0);
        if (!NT_SUCCESS(status))
        {
            err = NtError(L"BCryptCreateHash", status);
            break;
        }

        bool readOk = true;
        for (;;)
        {
            DWORD got = 0;
            if (!ReadFile(file, buffer.data(), static_cast<DWORD>(buffer.size()), &got, nullptr))
            {
                err = Win32Error(L"ReadFile", GetLastError());
                readOk = false;
                break;
            }
            if (got == 0) break;
            status = BCryptHashData(hash, buffer.data(), got, 0);
            if (!NT_SUCCESS(status))
            {
                err = NtError(L"BCryptHashData", status);
                readOk = false;
                break;
            }
        }
        if (!readOk) break;

        status = BCryptFinishHash(hash, digest.data(), static_cast<DWORD>(digest.size()), 0);
        if (!NT_SUCCESS(status))
        {
            err = NtError(L"BCryptFinishHash", status);
            break;
        }
        ok = true;
    } while (false);

    if (hash != nullptr) BCryptDestroyHash(hash);
    if (alg != nullptr) BCryptCloseAlgorithmProvider(alg, 0);
    CloseHandle(file);
    return ok;
}

bool ReadFileBytes(const fs::path& path, std::string& out, size_t maxBytes)
{
    out.clear();
    HANDLE file = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                              nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE) return false;

    char buffer[4096];
    bool ok = true;
    for (;;)
    {
        DWORD got = 0;
        if (!ReadFile(file, buffer, static_cast<DWORD>(sizeof(buffer)), &got, nullptr))
        {
            ok = false;
            break;
        }
        if (got == 0) break;
        if (out.size() + got > maxBytes)
        {
            ok = false;
            break;
        }
        out.append(buffer, got);
    }
    CloseHandle(file);
    return ok;
}

// Reads <root>/version.txt. Returns false (with out = 0.0.0) when missing or unparseable.
bool ReadLocalVersion(const fs::path& root, Version& out)
{
    out.parts = {0, 0, 0};
    std::string content;
    if (!ReadFileBytes(root / kVersionFileName, content, 4096)) return false;

    std::string line;
    size_t pos = 0;
    while (pos <= content.size())
    {
        const size_t nl = content.find('\n', pos);
        const std::string candidate = Trim(
            std::string_view(content).substr(pos, nl == std::string::npos ? std::string::npos : nl - pos));
        if (!candidate.empty())
        {
            line = candidate;
            break;
        }
        if (nl == std::string::npos) break;
        pos = nl + 1;
    }
    if (line.size() >= 8 && EqualsNoCase(std::string_view(line).substr(0, 8), "version="))
    {
        line = Trim(std::string_view(line).substr(8));
    }

    Version parsed;
    if (!ParseVersion(line, parsed)) return false;
    out = std::move(parsed);
    return true;
}

bool WriteVersionFile(const fs::path& root, const std::string& versionText, std::wstring& err)
{
    const fs::path finalPath = root / kVersionFileName;
    const fs::path tmpPath = root / kVersionTempName;
    std::string content = versionText;
    content += "\r\n";

    HANDLE file =
        CreateFileW(tmpPath.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE)
    {
        err = Win32Error(L"CreateFile", GetLastError());
        return false;
    }

    const DWORD length = static_cast<DWORD>(content.size());
    DWORD written = 0;
    BOOL ok = WriteFile(file, content.data(), length, &written, nullptr);
    DWORD code = ok ? ERROR_SUCCESS : GetLastError();
    if (ok && written != length)
    {
        ok = FALSE;
        code = ERROR_WRITE_FAULT;
    }
    if (ok && !FlushFileBuffers(file))
    {
        ok = FALSE;
        code = GetLastError();
    }
    CloseHandle(file);

    if (!ok)
    {
        DeleteFileW(tmpPath.c_str());
        err = Win32Error(L"WriteFile", code);
        return false;
    }
    if (!MoveFileExW(tmpPath.c_str(), finalPath.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH))
    {
        err = Win32Error(L"MoveFileEx", GetLastError());
        DeleteFileW(tmpPath.c_str());
        return false;
    }
    return true;
}

// ---------------------------------------------------------------------------
// URLs
// ---------------------------------------------------------------------------

bool IsUrlUnreserved(unsigned char c)
{
    return (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '-' || c == '.' ||
           c == '_' || c == '~';
}

std::wstring PercentEncodePath(const std::string& name)
{
    static constexpr wchar_t kHex[] = L"0123456789ABCDEF";
    std::wstring out;
    out.reserve(name.size() + 16);
    for (unsigned char c : name)
    {
        if (c == '/' || c == '\\')
        {
            out.push_back(L'/');
        }
        else if (IsUrlUnreserved(c))
        {
            out.push_back(static_cast<wchar_t>(c));
        }
        else
        {
            out.push_back(L'%');
            out.push_back(kHex[c >> 4]);
            out.push_back(kHex[c & 0x0F]);
        }
    }
    return out;
}

// File base URL is the manifest URL with its last path segment removed.
std::wstring BaseUrlFromManifestUrl(const std::wstring& manifestUrl)
{
    std::wstring base = manifestUrl;
    const size_t cut = base.find_first_of(L"?#");
    if (cut != std::wstring::npos) base.resize(cut);
    const size_t scheme = base.find(L"://");
    const size_t searchFrom = (scheme == std::wstring::npos) ? 0 : scheme + 3;
    const size_t slash = base.find_last_of(L'/');
    if (slash == std::wstring::npos || slash < searchFrom)
    {
        base.push_back(L'/');
        return base;
    }
    base.resize(slash + 1);
    return base;
}

// ---------------------------------------------------------------------------
// replace
// ---------------------------------------------------------------------------

struct StagedFile
{
    const ManifestEntry* entry = nullptr;
    fs::path finalPath;
    fs::path updatePath;
    fs::path oldPath;
    bool runningTarget = false;
};

bool IsRunningTargetName(const std::wstring& rel)
{
    const size_t slash = rel.find_last_of(L'\\');
    const std::wstring leaf = (slash == std::wstring::npos) ? rel : rel.substr(slash + 1);
    return _wcsicmp(leaf.c_str(), L"BnnyUI.exe") == 0 || _wcsicmp(leaf.c_str(), L"BnnyUpdater.exe") == 0;
}

void RemoveFileBestEffort(const fs::path& path)
{
    DeleteFileW(path.c_str());
}

void CleanupKnownOldFiles(const fs::path& root)
{
    RemoveFileBestEffort(root / L"BnnyUI.exe.old");
    RemoveFileBestEffort(root / L"BnnyUpdater.exe.old");
}

void CleanupStagedOldFiles(const std::vector<StagedFile>& staged)
{
    for (const StagedFile& f : staged)
    {
        if (f.runningTarget) RemoveFileBestEffort(f.oldPath);
    }
}

bool ApplyReplace(const StagedFile& f, std::wstring& err)
{
    const DWORD flags = MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH;

    // Non-running files, and running targets that are not locked, swap directly.
    if (MoveFileExW(f.updatePath.c_str(), f.finalPath.c_str(), flags)) return true;
    const DWORD firstError = GetLastError();

    if (!f.runningTarget)
    {
        err = Win32Error(L"MoveFileEx", firstError);
        return false;
    }

    // Running executable is locked: rename the target aside, then move the verified update in.
    RemoveFileBestEffort(f.oldPath);
    if (!MoveFileExW(f.finalPath.c_str(), f.oldPath.c_str(), MOVEFILE_WRITE_THROUGH))
    {
        const DWORD renameError = GetLastError();
        if (renameError == ERROR_FILE_NOT_FOUND || renameError == ERROR_PATH_NOT_FOUND)
        {
            if (MoveFileExW(f.updatePath.c_str(), f.finalPath.c_str(), flags)) return true;
        }
        err = Win32Error(L"MoveFileEx", firstError);
        return false;
    }

    if (!MoveFileExW(f.updatePath.c_str(), f.finalPath.c_str(), flags))
    {
        const DWORD moveError = GetLastError();
        MoveFileExW(f.oldPath.c_str(), f.finalPath.c_str(), flags); // restore the original
        err = Win32Error(L"MoveFileEx", moveError);
        return false;
    }
    return true;
}

// ---------------------------------------------------------------------------
// CLI and output
// ---------------------------------------------------------------------------

struct Options
{
    bool silent = true;
    bool check = false;
    bool help = false;
    std::wstring manifestUrl;
    std::wstring root;
};

const wchar_t kUsage[] =
    L"usage: BnnyUpdater [--silent|--verbose] [--check] [--manifest <url>] [--root <dir>]";

bool ParseOptions(int argc, wchar_t** argv, Options& opt, std::wstring& err)
{
    for (int i = 1; i < argc; ++i)
    {
        const std::wstring arg = argv[i];
        if (arg == L"--silent")
        {
            opt.silent = true;
        }
        else if (arg == L"--verbose" || arg == L"--no-silent")
        {
            opt.silent = false;
        }
        else if (arg == L"--check")
        {
            opt.check = true;
        }
        else if (arg == L"--help" || arg == L"-h" || arg == L"/?")
        {
            opt.help = true;
        }
        else if (arg == L"--manifest" || arg == L"--root")
        {
            if (i + 1 >= argc)
            {
                err = L"missing value for " + arg;
                return false;
            }
            (arg == L"--manifest" ? opt.manifestUrl : opt.root) = argv[++i];
            if ((arg == L"--manifest" ? opt.manifestUrl : opt.root).empty())
            {
                err = L"empty value for " + arg;
                return false;
            }
        }
        else if (arg.compare(0, 11, L"--manifest=") == 0)
        {
            opt.manifestUrl = arg.substr(11);
            if (opt.manifestUrl.empty())
            {
                err = L"empty value for --manifest";
                return false;
            }
        }
        else if (arg.compare(0, 7, L"--root=") == 0)
        {
            opt.root = arg.substr(7);
            if (opt.root.empty())
            {
                err = L"empty value for --root";
                return false;
            }
        }
        else
        {
            err = L"unknown argument: " + arg;
            return false;
        }
    }
    return true;
}

void WriteLine(const std::wstring& line)
{
    HANDLE out = GetStdHandle(STD_OUTPUT_HANDLE);
    if (out == nullptr || out == INVALID_HANDLE_VALUE) return;
    std::string bytes = Narrow(line);
    bytes += "\r\n";
    DWORD written = 0;
    WriteFile(out, bytes.data(), static_cast<DWORD>(bytes.size()), &written, nullptr);
}

void Status(bool silent, const std::wstring& line)
{
    if (!silent) WriteLine(L"BnnyUpdater: " + line);
}

fs::path GetExeDirectory()
{
    std::wstring buffer(MAX_PATH, L'\0');
    for (;;)
    {
        const DWORD n = GetModuleFileNameW(nullptr, buffer.data(), static_cast<DWORD>(buffer.size()));
        if (n == 0) return fs::path();
        if (n < static_cast<DWORD>(buffer.size()))
        {
            buffer.resize(n);
            break;
        }
        if (buffer.size() >= 32768) return fs::path();
        buffer.resize(buffer.size() * 2);
    }
    return fs::path(buffer).parent_path();
}

} // namespace

int wmain(int argc, wchar_t** argv)
{
    Options opt;
    std::wstring argErr;
    if (!ParseOptions(argc, argv, opt, argErr))
    {
        WriteLine(L"BnnyUpdater: " + argErr);
        WriteLine(kUsage);
        return 2;
    }
    if (opt.help)
    {
        WriteLine(kUsage);
        return 0;
    }

    fs::path root;
    if (!opt.root.empty())
    {
        std::error_code ec;
        root = fs::absolute(fs::path(opt.root), ec);
        if (ec) root = fs::path(opt.root);
        root = root.lexically_normal();
    }
    else
    {
        root = GetExeDirectory();
        if (root.empty())
        {
            if (opt.check)
            {
                WriteLine(L"error: cannot resolve executable directory");
                return 2;
            }
            Status(opt.silent, L"cannot resolve executable directory");
            return 0;
        }
    }

    // Stale .old files from an earlier self-update; best effort.
    CleanupKnownOldFiles(root);

    const std::wstring manifestUrl =
        opt.manifestUrl.empty() ? std::wstring(kDefaultManifestUrl) : opt.manifestUrl;

    HttpSession session;
    if (!session.valid())
    {
        if (opt.check)
        {
            WriteLine(L"error: WinHttpOpen failed");
            return 2;
        }
        Status(opt.silent, L"offline");
        return 0;
    }

    std::string manifestBody;
    DWORD httpStatus = 0;
    std::wstring httpErr;
    const bool transportOk = FetchManifest(session.get(), manifestUrl, manifestBody, httpStatus, httpErr);
    if (!transportOk || httpStatus != 200)
    {
        if (opt.check)
        {
            if (transportOk)
            {
                WriteLine(L"error: manifest HTTP " + std::to_wstring(httpStatus));
            }
            else
            {
                WriteLine(L"error: " + httpErr);
            }
            return 2;
        }
        if (transportOk)
        {
            Status(opt.silent, L"manifest unavailable (HTTP " + std::to_wstring(httpStatus) + L")");
        }
        else
        {
            Status(opt.silent, L"offline");
        }
        return 0;
    }

    Manifest manifest;
    std::wstring parseErr;
    if (!ParseManifest(manifestBody, manifest, parseErr))
    {
        if (opt.check)
        {
            WriteLine(L"error: " + parseErr);
            return 2;
        }
        Status(opt.silent, L"manifest error: " + parseErr);
        return 0;
    }

    if (opt.check)
    {
        WriteLine(Widen(manifest.versionText));
        return 0;
    }

    std::vector<StagedFile> staged;
    staged.reserve(manifest.entries.size());
    for (const ManifestEntry& entry : manifest.entries)
    {
        StagedFile f;
        f.entry = &entry;
        f.finalPath = root / fs::path(entry.rel);
        f.updatePath = f.finalPath;
        f.updatePath += L".update";
        f.oldPath = f.finalPath;
        f.oldPath += L".old";
        f.runningTarget = IsRunningTargetName(entry.rel);
        staged.push_back(std::move(f));
    }
    CleanupStagedOldFiles(staged);

    Version local;
    ReadLocalVersion(root, local);
    if (CompareVersions(manifest.version, local) <= 0)
    {
        Status(opt.silent, L"up to date (" + VersionToWide(local) + L")");
        return 0;
    }

    if (staged.empty())
    {
        Status(opt.silent, L"manifest error: no files listed");
        return 0;
    }

    {
        std::error_code ec;
        if (fs::exists(root, ec) && !fs::is_directory(root, ec))
        {
            Status(opt.silent, L"root is not a directory");
            return 0;
        }
    }

    // Download every file to <name>.update and verify its SHA-256 before touching targets.
    const std::wstring baseUrl = BaseUrlFromManifestUrl(manifestUrl);
    std::wstring failMsg;
    bool failed = false;

    for (const StagedFile& f : staged)
    {
        const fs::path parent = f.finalPath.parent_path();
        if (!parent.empty())
        {
            std::error_code dirEc;
            fs::create_directories(parent, dirEc);
            if (dirEc)
            {
                failMsg = L"cannot create directory for " + f.entry->rel;
                failed = true;
                break;
            }
        }

        const std::wstring url = baseUrl + PercentEncodePath(f.entry->name);
        std::wstring dlErr;
        if (!DownloadFile(session.get(), url, f.updatePath, dlErr))
        {
            failMsg = L"download " + f.entry->rel + L": " + dlErr;
            failed = true;
            break;
        }

        std::array<unsigned char, 32> digest{};
        std::wstring hashErr;
        if (!HashFileSha256(f.updatePath, digest, hashErr))
        {
            failMsg = L"hash " + f.entry->rel + L": " + hashErr;
            failed = true;
            break;
        }
        if (digest != f.entry->sha256)
        {
            failMsg = L"hash mismatch: " + f.entry->rel;
            failed = true;
            break;
        }
    }

    if (failed)
    {
        for (const StagedFile& f : staged) RemoveFileBestEffort(f.updatePath);
        Status(opt.silent, L"update failed: " + failMsg);
        return 0;
    }

    // Apply: regular files first, running executables (BnnyUI.exe / BnnyUpdater.exe) last.
    std::vector<const StagedFile*> order;
    order.reserve(staged.size());
    for (const StagedFile& f : staged)
    {
        if (!f.runningTarget) order.push_back(&f);
    }
    for (const StagedFile& f : staged)
    {
        if (f.runningTarget) order.push_back(&f);
    }

    for (const StagedFile* f : order)
    {
        std::wstring replaceErr;
        if (!ApplyReplace(*f, replaceErr))
        {
            failMsg = L"replace " + f->entry->rel + L": " + replaceErr;
            failed = true;
            break;
        }
    }

    if (failed)
    {
        for (const StagedFile& f : staged) RemoveFileBestEffort(f.updatePath);
        Status(opt.silent, L"update failed: " + failMsg);
        return 0;
    }

    std::wstring versionErr;
    if (!WriteVersionFile(root, manifest.versionText, versionErr))
    {
        Status(opt.silent, L"version.txt write failed: " + versionErr);
        return 0;
    }

    CleanupStagedOldFiles(staged);
    Status(opt.silent, L"updated " + VersionToWide(local) + L" -> " + VersionToWide(manifest.version));
    return 0;
}
