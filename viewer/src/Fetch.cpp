module;
#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <winhttp.h>
#else
#include <signal.h>
#include <spawn.h>
#include <sys/wait.h>
#include <unistd.h>
#include <cerrno>
#endif
module voxelkit.viewer;

import std;
import voxelkit;
import :data;

// Fetching a public volume: the HTTP client of the system, so that the program depends on no library for it. On Windows it is
// WinHTTP; elsewhere it is the curl program.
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
namespace {
/// Starts curl with these arguments; what it writes goes to `output` when one is given. 0: it could not be started.
pid_t startCurl(std::vector<std::string> arguments, int output = -1) {
    arguments.insert(arguments.begin(), "curl");
    std::vector<char*> words;
    for (auto& argument : arguments) words.push_back(argument.data());
    words.push_back(nullptr);
    posix_spawn_file_actions_t actions;
    posix_spawn_file_actions_init(&actions);
    if (output >= 0) posix_spawn_file_actions_adddup2(&actions, output, STDOUT_FILENO);
    pid_t child = 0;
    const bool started = posix_spawnp(&child, "curl", &actions, nullptr, words.data(), environ) == 0;
    posix_spawn_file_actions_destroy(&actions);
    return started ? child : 0;
}
/// The status curl ended with; -1 when it did not end by itself.
int ended(pid_t child) {
    int status = 0;
    while (waitpid(child, &status, 0) < 0 && errno == EINTR) {}
    return WIFEXITED(status) ? WEXITSTATUS(status) : -1;
}
/// What the server says the file weighs, 0 when it does not say.
double announcedSize(const std::string& url) {
    std::array<int, 2> ends{};
    if (pipe(ends.data()) != 0) return 0;
    const pid_t child = startCurl({"--silent", "--head", "--location", "--connect-timeout", "15", "--max-time", "30", "--", url}, ends[1]);
    close(ends[1]);
    std::string headers;
    std::array<char, 4096> block{};
    for (ssize_t got = 0; child && (got = read(ends[0], block.data(), block.size())) > 0;) headers.append(block.data(), static_cast<std::size_t>(got));
    close(ends[0]);
    if (!child || ended(child) != 0) return 0;
    // The last answer is that of the file: the ones before it are redirections.
    std::ranges::transform(headers, headers.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    const auto at = headers.rfind("\ncontent-length:");
    return at == std::string::npos ? 0 : std::strtod(headers.c_str() + at + 16, nullptr);
}
}  // namespace

Result<void> download(const std::string& url, const std::filesystem::path& to, const std::function<bool(double)>& progress) {
    auto partial = to;
    partial += ".part";
    std::error_code ignored;
    std::filesystem::remove(partial, ignored);
    const double expected = announcedSize(url);
    const pid_t child = startCurl({"--fail", "--silent", "--show-error", "--location", "--connect-timeout", "15", "--speed-time", "60", "--speed-limit", "1", "--output", partial.string(), "--", url});
    if (!child) return fail("{} cannot be fetched: the curl program is not installed", url);
    const auto received = [&] {
        std::error_code none;
        const auto size = std::filesystem::file_size(partial, none);
        return none ? 0.0 : static_cast<double>(size);
    };
    int status = 0;
    for (;;) {
        const pid_t done = waitpid(child, &status, WNOHANG);
        if (done == child || (done < 0 && errno != EINTR)) break;
        if (progress && !progress(expected > 0 ? std::min(received() / expected, 1.0) : 0.0)) {
            kill(child, SIGTERM);
            static_cast<void>(ended(child));
            std::filesystem::remove(partial, ignored);
            return fail("stopped");
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(100));
    }
    const int code = WIFEXITED(status) ? WEXITSTATUS(status) : -1;
    if (code != 0 || (expected > 0 && received() < expected)) {
        const double megabytes = received() / 1e6;
        std::filesystem::remove(partial, ignored);
        if (code == 127) return fail("{} cannot be fetched: the curl program is not installed", url);
        if (code == 22) return fail("{} is refused by its server", url);
        if (code == 0 || megabytes > 0) return fail("{} stopped answering after {:.0f} MB", url, megabytes);
        return fail("{} cannot be reached (error {} of curl)", url, code);
    }
    std::error_code error;
    std::filesystem::rename(partial, to, error);
    if (error) return fail("{} cannot be written: {}", to.string(), error.message());
    return {};
}
#endif

}  // namespace voxelkit::viewer
