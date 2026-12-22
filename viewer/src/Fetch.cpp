module;
#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <winhttp.h>
#endif
module voxelkit.viewer;

import std;
import voxelkit;
import :data;

// Fetching a public volume: the HTTP client of the system, so that the program depends on no library for it.
namespace voxelkit::viewer {

#ifdef _WIN32
namespace {
struct Handle {
    HINTERNET h{nullptr};
    ~Handle() {
        if (h) WinHttpCloseHandle(h);
    }
    explicit operator bool() const { return h != nullptr; }
};
std::wstring wide(std::string_view text) { return {text.begin(), text.end()}; }
}  // namespace

Result<void> download(const std::string& url, const std::filesystem::path& to, const std::function<bool(double)>& progress) {
    const auto address = wide(url);
    URL_COMPONENTS parts{};
    parts.dwStructSize = sizeof(parts);
    std::wstring host(256, L'\0'), path(4096, L'\0');
    parts.lpszHostName = host.data();
    parts.dwHostNameLength = static_cast<DWORD>(host.size());
    parts.lpszUrlPath = path.data();
    parts.dwUrlPathLength = static_cast<DWORD>(path.size());
    if (!WinHttpCrackUrl(address.c_str(), 0, 0, &parts)) return fail("{} is not an address", url);
    const Handle session{WinHttpOpen(L"VoxelKit", WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY, WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0)};
    if (!session) return fail("the network cannot be reached");
    WinHttpSetTimeouts(session.h, 15000, 15000, 30000, 60000);
    const Handle connection{WinHttpConnect(session.h, host.c_str(), parts.nPort, 0)};
    if (!connection) return fail("{} cannot be reached", url);
    const Handle request{WinHttpOpenRequest(connection.h, L"GET", path.c_str(), nullptr, WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES, parts.nScheme == INTERNET_SCHEME_HTTPS ? WINHTTP_FLAG_SECURE : 0)};
    if (!request) return fail("{} cannot be asked for", url);
    if (!WinHttpSendRequest(request.h, WINHTTP_NO_ADDITIONAL_HEADERS, 0, WINHTTP_NO_REQUEST_DATA, 0, 0, 0) || !WinHttpReceiveResponse(request.h, nullptr))
        return fail("{} does not answer (error {} of the system)", url, GetLastError());
    DWORD status = 0, size = sizeof(status);
    WinHttpQueryHeaders(request.h, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER, WINHTTP_HEADER_NAME_BY_INDEX, &status, &size, WINHTTP_NO_HEADER_INDEX);
    if (status != 200) return fail("{} answers {}", url, status);
    std::wstring lengthText(32, L'\0');
    size = static_cast<DWORD>(lengthText.size() * sizeof(wchar_t));
    double expected = 0;
    if (WinHttpQueryHeaders(request.h, WINHTTP_QUERY_CONTENT_LENGTH, WINHTTP_HEADER_NAME_BY_INDEX, lengthText.data(), &size, WINHTTP_NO_HEADER_INDEX)) expected = std::wcstod(lengthText.c_str(), nullptr);

    auto partial = to;
    partial += ".part";
    std::ofstream file(partial, std::ios::binary | std::ios::trunc);
    if (!file) return fail("{} cannot be written", partial.string());
    std::vector<char> block(1 << 18);
    double received = 0;
    for (;;) {
        DWORD read = 0;
        if (!WinHttpReadData(request.h, block.data(), static_cast<DWORD>(block.size()), &read)) {
            file.close();
            std::error_code ignored;
            std::filesystem::remove(partial, ignored);
            return fail("{} stopped answering after {:.0f} MB", url, received / 1e6);
        }
        if (read == 0) break;
        file.write(block.data(), read);
        received += read;
        if (progress && !progress(expected > 0 ? std::min(received / expected, 1.0) : 0.0)) {
            file.close();
            std::error_code ignored;
            std::filesystem::remove(partial, ignored);
            return fail("stopped");
        }
    }
    file.close();
    if (!file || (expected > 0 && received < expected)) {
        std::error_code ignored;
        std::filesystem::remove(partial, ignored);
        return fail("{} arrived incomplete", url);
    }
    std::error_code error;
    std::filesystem::rename(partial, to, error);
    if (error) return fail("{} cannot be written: {}", to.string(), error.message());
    return {};
}
#else
Result<void> download(const std::string& url, const std::filesystem::path&, const std::function<bool(double)>&) { return fail("{} cannot be fetched by this build: fetch it yourself and open the file", url); }
#endif

}  // namespace voxelkit::viewer
