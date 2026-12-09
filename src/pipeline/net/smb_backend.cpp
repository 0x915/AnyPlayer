// SPDX-License-Identifier: LGPL-2.1-or-later
//
// SMB2 / SMB3 后端（libsmb2）。libsmb2 内部自带 NTLMSSP / MD4 / AES-CCM，
// 不需要 OpenSSL，也不使用操作系统 SMB 客户端。
#include "cpap/pipeline/net_file.h"

#include <smb2/smb2.h>
#include <smb2/libsmb2.h>

#include <cstdio>
#include <fcntl.h>
#include <memory>
#include <string>

namespace cpap::net {

namespace {

std::string smbPath(const Url& url)
{
    return url.path.empty() ? std::string("/") : url.path;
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

class SmbSession {
public:
    SmbSession() = default;
    ~SmbSession() { close(); }

    SmbSession(const SmbSession&) = delete;
    SmbSession& operator=(const SmbSession&) = delete;

    bool connect(const Url& url, std::string* error)
    {
        close();
        ctx_ = smb2_init_context();
        if (!ctx_) {
            if (error)
                *error = "无法初始化 SMB 客户端";
            return false;
        }
        smb2_set_timeout(ctx_, 20);
        smb2_set_security_mode(ctx_, SMB2_NEGOTIATE_SIGNING_ENABLED);

        const Url auth = CredentialStore::instance().withCredentials(url);
        user_ = auth.user;
        password_ = auth.password;
        domain_ = auth.domain;
        if (!user_.empty())
            smb2_set_user(ctx_, user_.c_str());
        if (!password_.empty())
            smb2_set_password(ctx_, password_.c_str());
        if (!domain_.empty())
            smb2_set_domain(ctx_, domain_.c_str());

        const int rc = smb2_connect_share(ctx_, auth.host.c_str(), auth.share.c_str(),
                                          user_.empty() ? nullptr : user_.c_str());
        if (rc < 0) {
            if (error)
                *error = smb2_get_error(ctx_) ? smb2_get_error(ctx_) : "连接共享失败";
            close();
            return false;
        }
        return true;
    }

    void close()
    {
        if (ctx_) {
            smb2_destroy_context(ctx_);
            ctx_ = nullptr;
        }
    }

    smb2_context* ctx() const { return ctx_; }

private:
    smb2_context* ctx_ = nullptr;
    std::string user_;
    std::string password_;
    std::string domain_;
};

void fillStat(const Url& base, const std::string& name, const smb2_stat_64& st,
              DirEntry* out)
{
    out->name = name;
    out->url = childUrl(base, name);
    out->isDir = st.smb2_type == SMB2_TYPE_DIRECTORY;
    out->size = out->isDir ? 0 : static_cast<int64_t>(st.smb2_size);
    out->modified = static_cast<int64_t>(st.smb2_mtime);
}

class SmbFileSystem final : public IFileSystem {
public:
    bool list(const Url& url, std::vector<DirEntry>* out, std::string* error) override
    {
        SmbSession session;
        if (!session.connect(url, error))
            return false;

        smb2dir* dir = smb2_opendir(session.ctx(), smbPath(url).c_str());
        if (!dir) {
            if (error)
                *error = smb2_get_error(session.ctx())
                             ? smb2_get_error(session.ctx())
                             : "无法打开目录";
            return false;
        }

        while (const smb2dirent* entry = smb2_readdir(session.ctx(), dir)) {
            const std::string name = entry->name ? entry->name : "";
            if (name.empty() || name == "." || name == "..")
                continue;
            DirEntry item;
            fillStat(url, name, entry->st, &item);
            out->push_back(std::move(item));
        }
        smb2_closedir(session.ctx(), dir);
        return true;
    }

    bool stat(const Url& url, DirEntry* out, std::string* error) override
    {
        SmbSession session;
        if (!session.connect(url, error))
            return false;
        smb2_stat_64 st{};
        if (smb2_stat(session.ctx(), smbPath(url).c_str(), &st) < 0) {
            if (error)
                *error = smb2_get_error(session.ctx()) ? smb2_get_error(session.ctx())
                                                       : "无法读取文件信息";
            return false;
        }
        out->name = url.share;
        out->url = url.str();
        out->isDir = st.smb2_type == SMB2_TYPE_DIRECTORY;
        out->size = out->isDir ? 0 : static_cast<int64_t>(st.smb2_size);
        out->modified = static_cast<int64_t>(st.smb2_mtime);
        return true;
    }
};

class SmbFileSource final : public IFileSource {
public:
    ~SmbFileSource() override
    {
        if (handle_)
            smb2_close(session_.ctx(), handle_);
    }

    bool open(const Url& url, std::string* error)
    {
        if (!session_.connect(url, error))
            return false;
        handle_ = smb2_open(session_.ctx(), smbPath(url).c_str(), O_RDONLY);
        if (!handle_) {
            if (error)
                *error = smb2_get_error(session_.ctx())
                             ? smb2_get_error(session_.ctx())
                             : "无法打开文件";
            return false;
        }
        smb2_stat_64 st{};
        if (smb2_fstat(session_.ctx(), handle_, &st) == 0)
            size_ = static_cast<int64_t>(st.smb2_size);
        return true;
    }

    int read(uint8_t* buffer, int size) override
    {
        if (!handle_)
            return -1;
        if (size <= 0)
            return 0;
        const int rc = smb2_read(session_.ctx(), handle_, buffer, static_cast<uint32_t>(size));
        if (rc < 0) {
            error_ = smb2_get_error(session_.ctx()) ? smb2_get_error(session_.ctx()) : "读取失败";
            return -1;
        }
        if (rc == 0)
            eof_ = true;
        return rc;
    }

    int64_t seek(int64_t offset, int whence) override
    {
        if (!handle_)
            return -1;
        uint64_t position = 0;
        const int64_t rc = smb2_lseek(session_.ctx(), handle_, offset, whence, &position);
        if (rc < 0) {
            error_ = smb2_get_error(session_.ctx()) ? smb2_get_error(session_.ctx()) : "定位失败";
            return -1;
        }
        eof_ = false;
        return static_cast<int64_t>(position);
    }

    int64_t size() const override { return size_; }
    bool eof() const override { return eof_; }
    std::string lastError() const override { return error_; }

private:
    SmbSession session_;
    smb2fh* handle_ = nullptr;
    int64_t size_ = -1;
    bool eof_ = false;
    std::string error_;
};

} // namespace

std::unique_ptr<IFileSystem> createSmbFileSystem(std::string* error)
{
    (void)error;
    return std::make_unique<SmbFileSystem>();
}

std::unique_ptr<IFileSource> openSmbSource(const Url& url, std::string* error)
{
    auto source = std::make_unique<SmbFileSource>();
    if (!source->open(url, error))
        return nullptr;
    return source;
}

} // namespace cpap::net
