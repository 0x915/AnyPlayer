// SPDX-License-Identifier: LGPL-2.1-or-later
#include "cpap/pipeline/net_file.h"

#include <algorithm>
#include <cctype>
#include <cstring>

namespace cpap::net {

// 各后端由 CMake 按依赖是否齐全打开；net_file.cpp 本身不依赖第三方头文件。
#if defined(CPAP_NET_HAS_SMB)
std::unique_ptr<IFileSystem> createSmbFileSystem(std::string* error);
std::unique_ptr<IFileSource> openSmbSource(const Url& url, std::string* error);
#endif
#if defined(CPAP_NET_HAS_SMB1)
std::unique_ptr<IFileSystem> createSmb1FileSystem(std::string* error);
std::unique_ptr<IFileSource> openSmb1Source(const Url& url, std::string* error);
#endif
#if defined(CPAP_NET_HAS_CURL)
std::unique_ptr<IFileSystem> createCurlFileSystem(std::string* error);
#endif

namespace {
std::string lower(std::string value)
{
    std::transform(value.begin(), value.end(), value.begin(),
                   [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return value;
}

bool isHex(char c)
{
    return std::isxdigit(static_cast<unsigned char>(c)) != 0;
}

int hexValue(char c)
{
    if (c >= '0' && c <= '9')
        return c - '0';
    if (c >= 'a' && c <= 'f')
        return c - 'a' + 10;
    if (c >= 'A' && c <= 'F')
        return c - 'A' + 10;
    return -1;
}

std::string percentDecode(const std::string& text)
{
    std::string out;
    out.reserve(text.size());
    for (size_t i = 0; i < text.size(); ++i) {
        if (text[i] == '%' && i + 2 < text.size() && isHex(text[i + 1]) && isHex(text[i + 2])) {
            const int value = hexValue(text[i + 1]) * 16 + hexValue(text[i + 2]);
            out.push_back(static_cast<char>(value));
            i += 2;
        } else {
            out.push_back(text[i]);
        }
    }
    return out;
}

bool unreserved(unsigned char c)
{
    return std::isalnum(c) != 0 || c == '-' || c == '_' || c == '.' || c == '~';
}

std::string percentEncode(const std::string& text, bool keepSlash)
{
    static const char* hex = "0123456789ABCDEF";
    std::string out;
    out.reserve(text.size() + 8);
    for (unsigned char c : text) {
        if (unreserved(c) || (keepSlash && c == '/')) {
            out.push_back(static_cast<char>(c));
        } else {
            out.push_back('%');
            out.push_back(hex[c >> 4]);
            out.push_back(hex[c & 0x0F]);
        }
    }
    return out;
}

std::string parentPath(const std::string& path)
{
    if (path.empty() || path == "/")
        return {};
    std::string trimmed = path;
    while (trimmed.size() > 1 && trimmed.back() == '/')
        trimmed.pop_back();
    const size_t slash = trimmed.find_last_of('/');
    if (slash == std::string::npos || slash == 0)
        return {};
    return trimmed.substr(0, slash);
}

std::string hostWithBrackets(const std::string& host)
{
    if (host.find(':') != std::string::npos && (host.empty() || host.front() != '['))
        return "[" + host + "]";
    return host;
}

std::mutex g_caMutex;
std::string g_caBundle;

} // namespace

int defaultPort(const std::string& scheme)
{
    const std::string s = lower(scheme);
    if (s == "smb" || s == "smb1")
        return 445;
    if (s == "sftp")
        return 22;
    if (s == "ftp")
        return 21;
    if (s == "ftps")
        return 990;
    if (s == "http")
        return 80;
    if (s == "https")
        return 443;
    return 0;
}

Url Url::parse(const std::string& text, std::string* error)
{
    Url url;
    const size_t schemeEnd = text.find("://");
    if (schemeEnd == std::string::npos || schemeEnd == 0) {
        if (error)
            *error = "缺少 scheme://";
        return url;
    }
    url.scheme = lower(text.substr(0, schemeEnd));
    if (url.scheme != "smb" && url.scheme != "smb1" && url.scheme != "sftp"
        && url.scheme != "ftp" && url.scheme != "ftps" && url.scheme != "http"
        && url.scheme != "https") {
        if (error)
            *error = "不支持的协议：" + url.scheme;
        return url;
    }

    std::string rest = text.substr(schemeEnd + 3);
    std::string authority = rest;
    std::string rawPath;
    const size_t pathStart = rest.find_first_of("/?");
    if (pathStart != std::string::npos) {
        authority = rest.substr(0, pathStart);
        rawPath = rest.substr(pathStart);
    }

    // 路径里的反斜杠按分隔符处理（用户常直接粘贴 UNC 风格）。
    std::replace(rawPath.begin(), rawPath.end(), '\\', '/');

    std::string userInfo;
    const size_t at = authority.rfind('@');
    if (at != std::string::npos) {
        userInfo = authority.substr(0, at);
        authority = authority.substr(at + 1);
    }
    if (!userInfo.empty()) {
        const size_t colon = userInfo.find(':');
        url.user = percentDecode(userInfo.substr(0, colon));
        if (colon != std::string::npos)
            url.password = percentDecode(userInfo.substr(colon + 1));
    }

    std::string host = authority;
    std::string portText;
    if (!authority.empty() && authority.front() == '[') {
        const size_t close = authority.find(']');
        if (close != std::string::npos) {
            host = authority.substr(1, close - 1);
            if (close + 1 < authority.size() && authority[close + 1] == ':')
                portText = authority.substr(close + 2);
        }
    } else {
        const size_t colon = authority.rfind(':');
        if (colon != std::string::npos && authority.find(':') == colon) {
            host = authority.substr(0, colon);
            portText = authority.substr(colon + 1);
        }
    }
    if (host.empty()) {
        if (error)
            *error = "缺少主机名";
        return url;
    }
    url.host = host;
    if (!portText.empty()) {
        try {
            url.port = std::stoi(portText);
        } catch (...) {
            url.port = 0;
        }
    }

    std::string path = percentDecode(rawPath);
    while (path.size() > 1 && path.back() == '/')
        path.pop_back();
    if (path == "/")
        path.clear();

    if (url.scheme == "smb" || url.scheme == "smb1") {
        // 第一段是共享名，其余是共享内路径。
        std::string restPath = path;
        while (!restPath.empty() && restPath.front() == '/')
            restPath.erase(restPath.begin());
        if (restPath.empty()) {
            if (error)
                *error = "SMB 地址需要共享名，例如 smb://server/share";
            return url;
        }
        const size_t slash = restPath.find('/');
        if (slash == std::string::npos) {
            url.share = restPath;
        } else {
            url.share = restPath.substr(0, slash);
            url.path = restPath.substr(slash);
        }
    } else {
        url.path = path;
    }

    url.valid = (url.scheme != "smb" && url.scheme != "smb1") || !url.share.empty();
    if (!url.valid && error)
        *error = "无效的网络地址";
    return url;
}

std::string Url::str(bool withPassword) const
{
    std::string out = scheme + "://";
    if (!user.empty()) {
        out += percentEncode(user, false);
        if (withPassword && !password.empty())
            out += ":" + percentEncode(password, false);
        out += "@";
    }
    out += hostWithBrackets(host);
    if (port > 0 && port != defaultPort(scheme))
        out += ":" + std::to_string(port);

    if (scheme == "smb" || scheme == "smb1") {
        if (!share.empty()) {
            out += "/" + percentEncode(share, false);
            if (!path.empty()) {
                const std::string p = path.front() == '/' ? path : "/" + path;
                out += percentEncode(p, true);
            }
        }
    } else if (!path.empty()) {
        const std::string p = path.front() == '/' ? path : "/" + path;
        out += percentEncode(p, true);
    }
    return out;
}

std::string Url::hostKey() const
{
    const int resolved = port > 0 ? port : defaultPort(scheme);
    return scheme + "://" + hostWithBrackets(host) + ":" + std::to_string(resolved);
}

std::string Url::parent() const
{
    if (isRoot())
        return {};
    Url up = *this;
    up.path = parentPath(path);
    return up.str();
}

bool Url::isRoot() const
{
    return path.empty() || path == "/";
}

bool isNetworkUrl(const std::string& url)
{
    const size_t end = url.find("://");
    if (end == std::string::npos || end == 0)
        return false;
    const std::string scheme = lower(url.substr(0, end));
    return scheme == "smb" || scheme == "smb1" || scheme == "sftp" || scheme == "ftp"
           || scheme == "ftps" || scheme == "http" || scheme == "https";
}

bool needsCustomIo(const std::string& url)
{
    const size_t end = url.find("://");
    if (end == std::string::npos)
        return false;
    const std::string scheme = lower(url.substr(0, end));
    return scheme == "smb" || scheme == "smb1";
}

CredentialStore& CredentialStore::instance()
{
    static CredentialStore store;
    return store;
}

void CredentialStore::set(const std::string& hostKey, const Credentials& credentials)
{
    std::lock_guard<std::mutex> lock(mutex_);
    entries_[hostKey] = credentials;
}

void CredentialStore::remove(const std::string& hostKey)
{
    std::lock_guard<std::mutex> lock(mutex_);
    entries_.erase(hostKey);
}

Credentials CredentialStore::get(const std::string& hostKey) const
{
    std::lock_guard<std::mutex> lock(mutex_);
    const auto it = entries_.find(hostKey);
    return it == entries_.end() ? Credentials{} : it->second;
}

bool CredentialStore::has(const std::string& hostKey) const
{
    std::lock_guard<std::mutex> lock(mutex_);
    return entries_.find(hostKey) != entries_.end();
}

Url CredentialStore::withCredentials(const Url& url) const
{
    Url result = url;
    const Credentials stored = get(url.hostKey());
    if (result.user.empty()) {
        result.user = stored.user;
        result.password = stored.password;
    } else if (result.password.empty()) {
        result.password = stored.password;
    }
    if ((result.scheme == "smb" || result.scheme == "smb1") && result.domain.empty())
        result.domain = stored.domain;
    return result;
}

void setCaBundle(const std::string& path)
{
    std::lock_guard<std::mutex> lock(g_caMutex);
    g_caBundle = path;
}

std::string caBundle()
{
    std::lock_guard<std::mutex> lock(g_caMutex);
    return g_caBundle;
}

namespace {

/// `smb://` 优先 SMB2/3，失败后自动回退到 SMB1（老 NAS）。
class FallbackFileSystem final : public IFileSystem {
public:
    FallbackFileSystem(std::unique_ptr<IFileSystem> primary,
                       std::unique_ptr<IFileSystem> secondary)
        : primary_(std::move(primary)), secondary_(std::move(secondary)) {}

    bool list(const Url& url, std::vector<DirEntry>* out, std::string* error) override
    {
        std::string firstError;
        if (primary_ && primary_->list(url, out, &firstError))
            return true;
        return secondary_ && secondary_->list(url, out, error);
    }

    bool stat(const Url& url, DirEntry* out, std::string* error) override
    {
        std::string firstError;
        if (primary_ && primary_->stat(url, out, &firstError))
            return true;
        return secondary_ && secondary_->stat(url, out, error);
    }

private:
    std::unique_ptr<IFileSystem> primary_;
    std::unique_ptr<IFileSystem> secondary_;
};

} // namespace

std::unique_ptr<IFileSystem> createFileSystem(const std::string& scheme, std::string* error)
{
    if (scheme == "smb") {
#if defined(CPAP_NET_HAS_SMB) && defined(CPAP_NET_HAS_SMB1)
        return std::make_unique<FallbackFileSystem>(createSmbFileSystem(error),
                                                    createSmb1FileSystem(error));
#elif defined(CPAP_NET_HAS_SMB)
        return createSmbFileSystem(error);
#elif defined(CPAP_NET_HAS_SMB1)
        return createSmb1FileSystem(error);
#else
        if (error)
            *error = "SMB 后端未编译（缺少 libsmb2/libdsm）";
        return nullptr;
#endif
    }
    if (scheme == "smb1") {
#if defined(CPAP_NET_HAS_SMB1)
        return createSmb1FileSystem(error);
#else
        if (error)
            *error = "SMB1 后端未编译（缺少 libdsm）";
        return nullptr;
#endif
    }
    if (scheme == "sftp" || scheme == "ftp" || scheme == "ftps" || scheme == "http"
        || scheme == "https") {
#if defined(CPAP_NET_HAS_CURL)
        return createCurlFileSystem(error);
#else
        if (error)
            *error = "该协议后端未编译（缺少 libcurl）";
        return nullptr;
#endif
    }
    if (error)
        *error = "不支持的协议：" + scheme;
    return nullptr;
}

std::unique_ptr<IFileSource> openSource(const Url& url, std::string* error)
{
    if (url.scheme == "smb" || url.scheme == "smb1") {
        if (url.scheme == "smb") {
#if defined(CPAP_NET_HAS_SMB)
            std::string firstError;
            if (auto source = openSmbSource(url, &firstError))
                return source;
#endif
        }
#if defined(CPAP_NET_HAS_SMB1)
        if (auto source = openSmb1Source(url, error))
            return source;
        return nullptr;
#else
        if (error)
            *error = "SMB1 后端未编译（缺少 libdsm）";
        return nullptr;
#endif
    }
    if (error)
        *error = "该协议由 FFmpeg 直接打开，无需自定义 AVIO";
    return nullptr;
}

} // namespace cpap::net
