// SPDX-License-Identifier: LGPL-2.1-or-later
//
// SMB1（legacy CIFS）后端：使用成品的 libdsm（VideoLAN，LGPL-2.1+）。
// 仅用于只支持 SMB1 的老 NAS；SMB2/3 优先走 libsmb2。
#include "cpap/pipeline/net_file.h"

#ifdef _WIN32
# include <BaseTsd.h>
typedef SSIZE_T ssize_t;
#endif

extern "C" {
#include <bdsm.h>
}

#include <algorithm>
#include <cstring>
#include <memory>

#ifdef _WIN32
# include <winsock2.h>
# include <ws2tcpip.h>
#else
# include <arpa/inet.h>
# include <netdb.h>
# include <sys/socket.h>
#endif

namespace cpap::net {

namespace {

uint32_t resolveIPv4(const std::string& host)
{
#ifdef _WIN32
    static const bool started = [] {
        WSADATA data{};
        return WSAStartup(MAKEWORD(2, 2), &data) == 0;
    }();
    (void)started;
    addrinfo hints{};
    hints.ai_family = AF_INET;
    hints.ai_socktype = SOCK_STREAM;
    addrinfo* result = nullptr;
    if (getaddrinfo(host.c_str(), nullptr, &hints, &result) != 0 || !result)
        return 0;
    const uint32_t ip = reinterpret_cast<const sockaddr_in*>(result->ai_addr)->sin_addr.s_addr;
    freeaddrinfo(result);
    return ip;
#else
    addrinfo hints{};
    hints.ai_family = AF_INET;
    hints.ai_socktype = SOCK_STREAM;
    addrinfo* result = nullptr;
    if (getaddrinfo(host.c_str(), nullptr, &hints, &result) != 0 || !result)
        return 0;
    const uint32_t ip = reinterpret_cast<const sockaddr_in*>(result->ai_addr)->sin_addr.s_addr;
    freeaddrinfo(result);
    return ip;
#endif
}

std::string smbPath(const Url& url)
{
    std::string path = url.path;
    std::replace(path.begin(), path.end(), '/', '\\');
    if (path.empty())
        return "\\";
    if (path.front() != '\\')
        path.insert(path.begin(), '\\');
    return path;
}

std::string findPattern(const Url& url)
{
    std::string path = smbPath(url);
    if (path.empty() || path.back() != '\\')
        path += '\\';
    return path + "*";
}

std::string childUrl(const Url& base, const std::string& name)
{
    Url child = base;
    if (child.path.empty() || child.path == "/")
        child.path = "/" + name;
    else if (child.path.back() == '/')
        child.path += name;
    else
        child.path += "/" + name;
    return child.str();
}

class Smb1Session {
public:
    ~Smb1Session() { close(); }

    bool connect(const Url& url, std::string* error)
    {
        close();
        const Url auth = CredentialStore::instance().withCredentials(url);
        const uint32_t ip = resolveIPv4(auth.host);
        if (ip == 0) {
            if (error)
                *error = "无法解析主机：" + auth.host;
            return false;
        }

        session_ = smb_session_new();
        if (!session_) {
            if (error)
                *error = "libdsm 初始化失败";
            return false;
        }
        smb_session_set_creds(session_, auth.domain.c_str(), auth.user.c_str(),
                              auth.password.c_str());
        if (smb_session_connect(session_, auth.host.c_str(), ip, SMB_TRANSPORT_TCP) != DSM_SUCCESS) {
            if (error)
                *error = "SMB1 连接失败（" + auth.host + "）";
            // 连接失败时 libdsm 的 session 可能只初始化了一半，destroy 会崩；
            // 直接丢弃（每次连接都是新 session，泄漏量很小）。
            session_ = nullptr;
            return false;
        }
        connected_ = true;
        if (smb_session_login(session_) != DSM_SUCCESS) {
            if (error)
                *error = "SMB1 登录失败（检查用户名/密码/共享权限）";
            close();
            return false;
        }
        if (smb_tree_connect(session_, auth.share.c_str(), &tid_) != DSM_SUCCESS) {
            if (error)
                *error = "SMB1 无法连接共享：" + auth.share;
            close();
            return false;
        }
        return true;
    }

    void close()
    {
        if (session_) {
            // tree disconnect 只在已经连接成功时调用；否则忽略。
            if (connected_ && tid_ != 0)
                smb_tree_disconnect(session_, tid_);
            smb_session_destroy(session_);
            session_ = nullptr;
            tid_ = 0;
            connected_ = false;
        }
    }

    smb_session* session() const { return session_; }
    smb_tid tid() const { return tid_; }

private:
    smb_session* session_ = nullptr;
    smb_tid tid_ = 0;
    bool connected_ = false;
};

class Smb1FileSystem final : public IFileSystem {
public:
    bool list(const Url& url, std::vector<DirEntry>* out, std::string* error) override
    {
        Smb1Session session;
        if (!session.connect(url, error))
            return false;

        const std::string pattern = findPattern(url);
        smb_stat_list list = smb_find(session.session(), session.tid(), pattern.c_str());
        if (!list) {
            // 空目录也可能返回 NULL；用 NT status 区分。
            const uint32_t status = smb_session_get_nt_status(session.session());
            if (status != 0) {
                if (error)
                    *error = "SMB1 列目录失败（NT status " + std::to_string(status) + "）";
                return false;
            }
            return true;
        }

        const size_t count = smb_stat_list_count(list);
        for (size_t i = 0; i < count; ++i) {
            smb_stat st = smb_stat_list_at(list, i);
            if (!st)
                continue;
            const char* rawName = smb_stat_name(st);
            const std::string name = rawName ? rawName : "";
            if (name.empty() || name == "." || name == "..")
                continue;
            DirEntry entry;
            entry.name = name;
            entry.isDir = smb_stat_get(st, SMB_STAT_ISDIR) != 0;
            entry.size = entry.isDir ? 0 : static_cast<int64_t>(smb_stat_get(st, SMB_STAT_SIZE));
            entry.modified = static_cast<int64_t>(smb_stat_get(st, SMB_STAT_MTIME));
            entry.url = childUrl(url, name);
            out->push_back(std::move(entry));
        }
        smb_stat_list_destroy(list);
        return true;
    }

    bool stat(const Url& url, DirEntry* out, std::string* error) override
    {
        Smb1Session session;
        if (!session.connect(url, error))
            return false;
        smb_stat st = smb_fstat(session.session(), session.tid(), smbPath(url).c_str());
        if (!st) {
            if (error)
                *error = "SMB1 无法读取文件信息";
            return false;
        }
        out->name = url.share;
        out->url = url.str();
        out->isDir = smb_stat_get(st, SMB_STAT_ISDIR) != 0;
        out->size = out->isDir ? 0 : static_cast<int64_t>(smb_stat_get(st, SMB_STAT_SIZE));
        out->modified = static_cast<int64_t>(smb_stat_get(st, SMB_STAT_MTIME));
        smb_stat_destroy(st);
        return true;
    }
};

class Smb1FileSource final : public IFileSource {
public:
    ~Smb1FileSource() override
    {
        if (session_.session() && fd_ != 0)
            smb_fclose(session_.session(), fd_);
    }

    bool open(const Url& url, std::string* error)
    {
        if (!session_.connect(url, error))
            return false;
        if (smb_fopen(session_.session(), session_.tid(), smbPath(url).c_str(),
                      SMB_MOD_READ, &fd_) != DSM_SUCCESS) {
            if (error)
                *error = "SMB1 无法打开文件";
            return false;
        }
        smb_stat st = smb_stat_fd(session_.session(), fd_);
        if (st) {
            size_ = static_cast<int64_t>(smb_stat_get(st, SMB_STAT_SIZE));
            smb_stat_destroy(st);
        }
        return true;
    }

    int read(uint8_t* buffer, int size) override
    {
        if (!session_.session() || fd_ == 0 || size <= 0)
            return size <= 0 ? 0 : -1;
        const ssize_t rc = smb_fread(session_.session(), fd_, buffer, static_cast<size_t>(size));
        if (rc < 0) {
            error_ = "SMB1 读取失败";
            return -1;
        }
        if (rc == 0)
            eof_ = true;
        return static_cast<int>(rc);
    }

    int64_t seek(int64_t offset, int whence) override
    {
        if (!session_.session() || fd_ == 0)
            return -1;
        const ssize_t rc = smb_fseek(session_.session(), fd_, static_cast<off_t>(offset), whence);
        if (rc < 0) {
            error_ = "SMB1 定位失败";
            return -1;
        }
        eof_ = false;
        return static_cast<int64_t>(rc);
    }

    int64_t size() const override { return size_; }
    bool eof() const override { return eof_; }
    std::string lastError() const override { return error_; }

private:
    Smb1Session session_;
    smb_fd fd_ = 0;
    int64_t size_ = -1;
    bool eof_ = false;
    std::string error_;
};

} // namespace

std::unique_ptr<IFileSystem> createSmb1FileSystem(std::string* error)
{
    (void)error;
    return std::make_unique<Smb1FileSystem>();
}

std::unique_ptr<IFileSource> openSmb1Source(const Url& url, std::string* error)
{
    auto source = std::make_unique<Smb1FileSource>();
    if (!source->open(url, error))
        return nullptr;
    return source;
}

} // namespace cpap::net
