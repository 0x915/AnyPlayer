// SPDX-License-Identifier: LGPL-2.1-or-later
//
// FTP(S) / SFTP / HTTP(S)-WebDAV 目录列举后端（libcurl）。
// 播放不经过这里：这些协议由 FFmpeg 自己的协议实现直接打开。
#include "cpap/pipeline/net_file.h"

#include <curl/curl.h>

#include <algorithm>
#include <cctype>
#include <cstring>
#include <ctime>
#include <mutex>
#include <sstream>

namespace cpap::net {

namespace {

void ensureCurl()
{
    static std::once_flag flag;
    std::call_once(flag, [] { curl_global_init(CURL_GLOBAL_DEFAULT); });
}

size_t writeToString(char* data, size_t size, size_t count, void* user)
{
    auto* text = static_cast<std::string*>(user);
    text->append(data, size * count);
    return size * count;
}

class CurlHandle {
public:
    CurlHandle()
    {
        ensureCurl();
        handle_ = curl_easy_init();
    }
    ~CurlHandle()
    {
        if (handle_)
            curl_easy_cleanup(handle_);
    }
    CurlHandle(const CurlHandle&) = delete;
    CurlHandle& operator=(const CurlHandle&) = delete;

    CURL* get() const { return handle_; }
    explicit operator bool() const { return handle_ != nullptr; }

private:
    CURL* handle_ = nullptr;
};

std::string trim(std::string text)
{
    while (!text.empty() && std::isspace(static_cast<unsigned char>(text.front())))
        text.erase(text.begin());
    while (!text.empty() && std::isspace(static_cast<unsigned char>(text.back())))
        text.pop_back();
    return text;
}

std::string lower(std::string text)
{
    std::transform(text.begin(), text.end(), text.begin(),
                   [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return text;
}

bool iequals(const std::string& a, const std::string& b)
{
    return a.size() == b.size()
           && std::equal(a.begin(), a.end(), b.begin(), [](char x, char y) {
                  return std::tolower(static_cast<unsigned char>(x))
                         == std::tolower(static_cast<unsigned char>(y));
              });
}

std::string percentDecodePath(const std::string& text)
{
    std::string out;
    out.reserve(text.size());
    for (size_t i = 0; i < text.size(); ++i) {
        if (text[i] == '%' && i + 2 < text.size()
            && std::isxdigit(static_cast<unsigned char>(text[i + 1]))
            && std::isxdigit(static_cast<unsigned char>(text[i + 2]))) {
            const auto hex = [](char c) {
                if (c >= '0' && c <= '9')
                    return c - '0';
                return std::tolower(static_cast<unsigned char>(c)) - 'a' + 10;
            };
            out.push_back(static_cast<char>(hex(text[i + 1]) * 16 + hex(text[i + 2])));
            i += 2;
        } else {
            out.push_back(text[i]);
        }
    }
    return out;
}

std::string xmlUnescape(const std::string& text)
{
    std::string out;
    out.reserve(text.size());
    for (size_t i = 0; i < text.size(); ++i) {
        if (text.compare(i, 5, "&amp;") == 0) {
            out.push_back('&');
            i += 4;
        } else if (text.compare(i, 4, "&lt;") == 0) {
            out.push_back('<');
            i += 3;
        } else if (text.compare(i, 4, "&gt;") == 0) {
            out.push_back('>');
            i += 3;
        } else if (text.compare(i, 6, "&quot;") == 0) {
            out.push_back('"');
            i += 5;
        } else if (text.compare(i, 6, "&apos;") == 0) {
            out.push_back('\'');
            i += 5;
        } else {
            out.push_back(text[i]);
        }
    }
    return out;
}

std::string urlForDirectory(const Url& url)
{
    std::string text = url.str(false);
    if (text.empty() || text.back() != '/')
        text.push_back('/');
    return text;
}

std::string encodePathForUrl(const std::string& path)
{
    // 目录名可能含空格/中文：按 UTF-8 字节做最小转义（保留 '/'）。
    static const char* hex = "0123456789ABCDEF";
    std::string out;
    for (unsigned char c : path) {
        const bool safe = std::isalnum(c) || c == '-' || c == '_' || c == '.' || c == '~'
                          || c == '/' || c == ':';
        if (safe) {
            out.push_back(static_cast<char>(c));
        } else {
            out.push_back('%');
            out.push_back(hex[c >> 4]);
            out.push_back(hex[c & 0x0F]);
        }
    }
    return out;
}

std::string childUrl(const Url& base, const std::string& name, bool isDir)
{
    Url child = base;
    std::string segment = encodePathForUrl(name);
    if (child.path.empty() || child.path == "/")
        child.path = "/" + segment;
    else
        child.path += "/" + segment;
    if (isDir)
        child.path += "/";
    return child.str();
}

void configureHandle(CURL* handle, const Url& url, const Url& auth, std::string* body,
                     std::string* error)
{
    (void)error;
    curl_easy_setopt(handle, CURLOPT_URL, url.str(false).c_str());
    curl_easy_setopt(handle, CURLOPT_WRITEFUNCTION, writeToString);
    curl_easy_setopt(handle, CURLOPT_WRITEDATA, body);
    curl_easy_setopt(handle, CURLOPT_FOLLOWLOCATION, 1L);
    curl_easy_setopt(handle, CURLOPT_CONNECTTIMEOUT, 12L);
    curl_easy_setopt(handle, CURLOPT_TIMEOUT, 30L);
    curl_easy_setopt(handle, CURLOPT_NOSIGNAL, 1L);
    curl_easy_setopt(handle, CURLOPT_USERAGENT, "cpAnyPlayer/0.1");
    curl_easy_setopt(handle, CURLOPT_SSL_VERIFYPEER, 1L);
    curl_easy_setopt(handle, CURLOPT_SSL_VERIFYHOST, 2L);

    const std::string ca = caBundle();
    if (!ca.empty())
        curl_easy_setopt(handle, CURLOPT_CAINFO, ca.c_str());

    if (url.scheme == "sftp") {
        curl_easy_setopt(handle, CURLOPT_SSH_AUTH_TYPES,
                         static_cast<long>(CURLSSH_AUTH_ANY));
        const Credentials credentials = CredentialStore::instance().get(auth.hostKey());
        if (!credentials.keyFile.empty())
            curl_easy_setopt(handle, CURLOPT_SSH_PRIVATE_KEYFILE,
                             credentials.keyFile.c_str());
        if (!credentials.keyPassphrase.empty())
            curl_easy_setopt(handle, CURLOPT_KEYPASSWD, credentials.keyPassphrase.c_str());
        if (!credentials.knownHosts.empty())
            curl_easy_setopt(handle, CURLOPT_SSH_KNOWNHOSTS, credentials.knownHosts.c_str());
    }

    if (!auth.user.empty())
        curl_easy_setopt(handle, CURLOPT_USERNAME, auth.user.c_str());
    if (!auth.password.empty())
        curl_easy_setopt(handle, CURLOPT_PASSWORD, auth.password.c_str());
}

bool perform(CURL* handle, std::string* error)
{
    const CURLcode code = curl_easy_perform(handle);
    if (code != CURLE_OK) {
        if (error)
            *error = curl_easy_strerror(code);
        return false;
    }
    return true;
}

long responseCode(CURL* handle)
{
    long code = 0;
    curl_easy_getinfo(handle, CURLINFO_RESPONSE_CODE, &code);
    return code;
}

void parseUnixListingLine(const std::string& raw, const Url& base,
                          std::vector<DirEntry>* out)
{
    const std::string line = trim(raw);
    if (line.empty() || lower(line) == "total" || line.rfind("total ", 0) == 0)
        return;

    // ls -l 风格：drwxr-xr-x 2 user group 4096 2024-01-01 12:00 name
    if (line.size() > 10 && (line[0] == 'd' || line[0] == '-' || line[0] == 'l')) {
        std::istringstream stream(line);
        std::vector<std::string> fields;
        std::string field;
        size_t position = 0;
        size_t nameStart = std::string::npos;
        // ls -l / libssh2 longname 在文件名前固定 8 个字段：
        // perms links owner group size month day time
        for (int i = 0; i < 8 && stream >> field; ++i) {
            const size_t found = line.find(field, position);
            if (found == std::string::npos)
                break;
            position = found + field.size();
            fields.push_back(field);
            if (i == 7)
                nameStart = position;
        }
        if (fields.size() >= 5 && nameStart != std::string::npos) {
            std::string name = trim(line.substr(nameStart));
            if (name.empty() || name == "." || name == "..")
                return;
            const bool isDir = line[0] == 'd';
            DirEntry entry;
            entry.name = name;
            entry.isDir = isDir;
            entry.url = childUrl(base, name, isDir);
            try {
                entry.size = static_cast<int64_t>(std::stoll(fields[4]));
            } catch (...) {
                entry.size = 0;
            }
            out->push_back(std::move(entry));
        }
        return;
    }

    // DOS 风格：01-01-24  12:00PM       <DIR>          name
    if (line.size() > 10 && std::isdigit(static_cast<unsigned char>(line[0]))) {
        std::istringstream stream(line);
        std::string date;
        std::string time;
        std::string sizeToken;
        stream >> date >> time >> sizeToken;
        const size_t nameStart = line.find(sizeToken, 0);
        if (nameStart != std::string::npos) {
            std::string name = trim(line.substr(nameStart + sizeToken.size()));
            if (name.empty() || name == "." || name == "..")
                return;
            DirEntry entry;
            entry.isDir = iequals(sizeToken, "<DIR>") || sizeToken.back() == '>';
            entry.name = name;
            entry.url = childUrl(base, name, entry.isDir);
            if (!entry.isDir) {
                try {
                    entry.size = static_cast<int64_t>(std::stoll(sizeToken));
                } catch (...) {
                    entry.size = 0;
                }
            }
            out->push_back(std::move(entry));
        }
        return;
    }

    // SFTP 某些实现把 longname 退化成纯名字。
    std::string name = line;
    bool isDir = false;
    if (!name.empty() && name.back() == '/') {
        name.pop_back();
        isDir = true;
    }
    if (name.empty() || name == "." || name == "..")
        return;
    DirEntry entry;
    entry.name = name;
    entry.isDir = isDir;
    entry.url = childUrl(base, name, isDir);
    out->push_back(std::move(entry));
}

void parseMlsdLine(const std::string& raw, const Url& base, std::vector<DirEntry>* out)
{
    const std::string line = trim(raw);
    if (line.empty())
        return;
    const size_t space = line.find(' ');
    if (space == std::string::npos)
        return;
    const std::string facts = line.substr(0, space);
    const std::string name = trim(line.substr(space + 1));
    if (name.empty() || name == "." || name == "..")
        return;

    DirEntry entry;
    entry.name = name;
    std::istringstream stream(facts);
    std::string fact;
    while (std::getline(stream, fact, ';')) {
        const size_t eq = fact.find('=');
        if (eq == std::string::npos)
            continue;
        const std::string key = lower(fact.substr(0, eq));
        const std::string value = fact.substr(eq + 1);
        if (key == "type") {
            if (value == "dir")
                entry.isDir = true;
            else if (value == "cdir" || value == "pdir")
                return;
        } else if (key == "size") {
            try {
                entry.size = static_cast<int64_t>(std::stoll(value));
            } catch (...) {
                entry.size = 0;
            }
        }
    }
    entry.url = childUrl(base, name, entry.isDir);
    out->push_back(std::move(entry));
}

size_t findOpenTag(const std::string& xml, const std::string& tag, size_t from,
                   size_t* nameEnd)
{
    size_t index = from;
    while ((index = xml.find('<', index)) != std::string::npos) {
        if (index + 1 >= xml.size()) {
            ++index;
            continue;
        }
        if (xml[index + 1] == '?' || xml[index + 1] == '!' || xml[index + 1] == '/') {
            ++index;
            continue;
        }
        size_t cursor = index + 1;
        size_t colon = std::string::npos;
        while (cursor < xml.size() && xml[cursor] != '>' && xml[cursor] != '/'
               && !std::isspace(static_cast<unsigned char>(xml[cursor]))) {
            if (xml[cursor] == ':')
                colon = cursor;
            ++cursor;
        }
        const size_t start = colon == std::string::npos ? index + 1 : colon + 1;
        const std::string local = xml.substr(start, cursor - start);
        if (iequals(local, tag)) {
            const size_t close = xml.find('>', cursor);
            if (close == std::string::npos)
                return std::string::npos;
            *nameEnd = close;
            return index;
        }
        index = cursor;
    }
    return std::string::npos;
}

size_t findCloseTag(const std::string& xml, const std::string& tag, size_t from)
{
    size_t index = from;
    while ((index = xml.find("</", index)) != std::string::npos) {
        size_t cursor = index + 2;
        size_t colon = std::string::npos;
        while (cursor < xml.size() && xml[cursor] != '>'
               && !std::isspace(static_cast<unsigned char>(xml[cursor]))) {
            if (xml[cursor] == ':')
                colon = cursor;
            ++cursor;
        }
        const size_t start = colon == std::string::npos ? index + 2 : colon + 1;
        const std::string local = xml.substr(start, cursor - start);
        if (iequals(local, tag))
            return index;
        index = cursor;
    }
    return std::string::npos;
}

bool elementText(const std::string& block, const std::string& tag, std::string* text)
{
    size_t nameEnd = 0;
    const size_t open = findOpenTag(block, tag, 0, &nameEnd);
    if (open == std::string::npos)
        return false;
    const size_t close = findCloseTag(block, tag, nameEnd + 1);
    if (close == std::string::npos)
        return false;
    *text = xmlUnescape(trim(block.substr(nameEnd + 1, close - nameEnd - 1)));
    return true;
}

bool containsElement(const std::string& block, const std::string& tag)
{
    size_t nameEnd = 0;
    return findOpenTag(block, tag, 0, &nameEnd) != std::string::npos;
}

} // namespace

class CurlFileSystem final : public IFileSystem {
public:
    bool list(const Url& url, std::vector<DirEntry>* out, std::string* error) override
    {
        if (url.scheme == "sftp")
            return listSftp(url, out, error);
        if (url.scheme == "ftp" || url.scheme == "ftps")
            return listFtp(url, out, error);
        if (url.scheme == "http" || url.scheme == "https")
            return listHttp(url, out, error);
        if (error)
            *error = "不支持的协议：" + url.scheme;
        return false;
    }

    bool stat(const Url& url, DirEntry* out, std::string* error) override
    {
        if (url.scheme != "http" && url.scheme != "https") {
            if (error)
                *error = "该协议暂不支持 stat";
            return false;
        }
        CurlHandle handle;
        if (!handle) {
            if (error)
                *error = "无法初始化 HTTP 客户端";
            return false;
        }
        std::string body;
        const Url auth = CredentialStore::instance().withCredentials(url);
        configureHandle(handle.get(), url, auth, &body, error);
        curl_easy_setopt(handle.get(), CURLOPT_NOBODY, 1L);
        if (!perform(handle.get(), error))
            return false;
        out->name = url.path;
        out->url = url.str();
        curl_off_t length = 0;
        if (curl_easy_getinfo(handle.get(), CURLINFO_CONTENT_LENGTH_DOWNLOAD_T, &length)
                == CURLE_OK
            && length >= 0) {
            out->size = static_cast<int64_t>(length);
        }
        return true;
    }

private:
    bool listSftp(const Url& url, std::vector<DirEntry>* out, std::string* error)
    {
        CurlHandle handle;
        if (!handle) {
            if (error)
                *error = "无法初始化 SFTP 客户端";
            return false;
        }
        std::string body;
        const Url auth = CredentialStore::instance().withCredentials(url);
        Url target = url;
        target.path = url.path.empty() ? "/" : url.path;
        if (target.path.back() != '/')
            target.path.push_back('/');
        configureHandle(handle.get(), target, auth, &body, error);
        // libssh2 后端在不设置 DIRLISTONLY 时返回 ls -l 风格的长条目，
        // 里面带有目录标志与大小。
        if (!perform(handle.get(), error))
            return false;

        std::istringstream stream(body);
        std::string line;
        while (std::getline(stream, line))
            parseUnixListingLine(line, url, out);
        return true;
    }

    bool listFtp(const Url& url, std::vector<DirEntry>* out, std::string* error)
    {
        // 先试 MLSD（返回机器可读的 type/size），失败再回退到 LIST。
        {
            CurlHandle handle;
            if (!handle) {
                if (error)
                    *error = "无法初始化 FTP 客户端";
                return false;
            }
            std::string body;
            const Url auth = CredentialStore::instance().withCredentials(url);
            Url target = url;
            target.path = url.path.empty() ? "/" : url.path;
            if (target.path.back() != '/')
                target.path.push_back('/');
            configureHandle(handle.get(), target, auth, &body, error);
            curl_easy_setopt(handle.get(), CURLOPT_CUSTOMREQUEST, "MLSD");
            if (perform(handle.get(), error)) {
                const long code = responseCode(handle.get());
                if (code >= 200 && code < 300) {
                    std::istringstream stream(body);
                    std::string line;
                    while (std::getline(stream, line))
                        parseMlsdLine(line, url, out);
                    return true;
                }
            }
        }

        CurlHandle handle;
        if (!handle) {
            if (error)
                *error = "无法初始化 FTP 客户端";
            return false;
        }
        std::string body;
        const Url auth = CredentialStore::instance().withCredentials(url);
        Url target = url;
        target.path = url.path.empty() ? "/" : url.path;
        if (target.path.back() != '/')
            target.path.push_back('/');
        configureHandle(handle.get(), target, auth, &body, error);
        curl_easy_setopt(handle.get(), CURLOPT_DIRLISTONLY, 1L);
        if (!perform(handle.get(), error))
            return false;

        std::istringstream stream(body);
        std::string line;
        while (std::getline(stream, line))
            parseUnixListingLine(line, url, out);
        return true;
    }

    bool listHttp(const Url& url, std::vector<DirEntry>* out, std::string* error)
    {
        CurlHandle handle;
        if (!handle) {
            if (error)
                *error = "无法初始化 HTTP 客户端";
            return false;
        }
        std::string body;
        const Url auth = CredentialStore::instance().withCredentials(url);
        Url target = url;
        target.path = url.path.empty() ? "/" : url.path;
        if (target.path.back() != '/')
            target.path.push_back('/');
        configureHandle(handle.get(), target, auth, &body, error);

        static const char* request =
            "<?xml version=\"1.0\" encoding=\"utf-8\"?>"
            "<D:propfind xmlns:D=\"DAV:\"><D:prop>"
            "<D:resourcetype/><D:getcontentlength/><D:getlastmodified/>"
            "</D:prop></D:propfind>";
        curl_slist* headers = nullptr;
        headers = curl_slist_append(headers, "Depth: 1");
        headers = curl_slist_append(headers, "Content-Type: text/xml; charset=utf-8");
        curl_easy_setopt(handle.get(), CURLOPT_HTTPHEADER, headers);
        curl_easy_setopt(handle.get(), CURLOPT_CUSTOMREQUEST, "PROPFIND");
        curl_easy_setopt(handle.get(), CURLOPT_POSTFIELDS, request);
        curl_easy_setopt(handle.get(), CURLOPT_POSTFIELDSIZE,
                         static_cast<long>(std::strlen(request)));

        const bool ok = perform(handle.get(), error);
        const long code = ok ? responseCode(handle.get()) : 0;
        curl_slist_free_all(headers);
        if (!ok)
            return false;
        if (code != 207 && code != 200) {
            if (error)
                *error = "服务器不支持 WebDAV 目录列表（HTTP " + std::to_string(code) + "）";
            return false;
        }

        size_t cursor = 0;
        while (true) {
            size_t nameEnd = 0;
            const size_t open = findOpenTag(body, "response", cursor, &nameEnd);
            if (open == std::string::npos)
                break;
            const size_t close = findCloseTag(body, "response", nameEnd + 1);
            if (close == std::string::npos)
                break;
            const std::string block = body.substr(nameEnd + 1, close - nameEnd - 1);
            cursor = close + 1;

            std::string href;
            if (!elementText(block, "href", &href))
                continue;
            href = trim(href);
            const bool hrefDir = !href.empty() && href.back() == '/';
            while (href.size() > 1 && href.back() == '/')
                href.pop_back();
            if (href.empty())
                continue;

            std::string path;
            if (href.find("://") != std::string::npos) {
                Url parsed = Url::parse(href);
                if (!parsed.valid)
                    continue;
                path = parsed.path;
            } else {
                path = percentDecodePath(href);
            }
            if (path.empty() || path == "/")
                continue;
            const std::string basePath = url.path;
            std::string comparable = path;
            while (comparable.size() > 1 && comparable.back() == '/')
                comparable.pop_back();
            std::string comparableBase = basePath;
            while (comparableBase.size() > 1 && comparableBase.back() == '/')
                comparableBase.pop_back();
            if (comparable == comparableBase)
                continue;

            const size_t slash = comparable.find_last_of('/');
            const std::string name = comparable.substr(slash == std::string::npos ? 0 : slash + 1);
            if (name.empty())
                continue;

            DirEntry entry;
            entry.name = name;
            entry.isDir = containsElement(block, "collection") || hrefDir;
            std::string text;
            if (!entry.isDir && elementText(block, "getcontentlength", &text)) {
                try {
                    entry.size = static_cast<int64_t>(std::stoll(text));
                } catch (...) {
                    entry.size = 0;
                }
            }
            if (elementText(block, "getlastmodified", &text)) {
                const time_t parsed = curl_getdate(text.c_str(), nullptr);
                if (parsed > 0)
                    entry.modified = static_cast<int64_t>(parsed);
            }

            Url child = url;
            child.path = comparable;
            if (entry.isDir)
                child.path += "/";
            entry.url = child.str();
            out->push_back(std::move(entry));
        }
        return true;
    }
};

std::unique_ptr<IFileSystem> createCurlFileSystem(std::string* error)
{
    (void)error;
    return std::make_unique<CurlFileSystem>();
}

} // namespace cpap::net
