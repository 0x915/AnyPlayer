// SPDX-License-Identifier: LGPL-2.1-or-later
//
// 平台无关的网络文件共享客户端（doc/20 §3）。
//
// 只依赖自带的动态库：
//   · libsmb2      → SMB2 / SMB3（浏览 + 读取，供 FFmpeg AVIO 使用）
//   · libcurl      → FTP(S) / SFTP / HTTP(S) / WebDAV（目录列举；播放交给 FFmpeg 自身协议）
//   · libssh2      → 由 libcurl 在运行时用于 SFTP
// 不调用 Windows SMB 重定向器，也不使用系统挂载点。
#pragma once

#include <cstdint>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

namespace cpap::net {

/// 解析后的网络位置。`smb://user@host:445/share/dir`：
/// scheme=smb, user=user, host=host, port=445, share=share, path=/dir。
struct Url {
    std::string scheme;    ///< 小写：smb / sftp / ftp / ftps / http / https
    std::string host;      ///< 不含 IPv6 方括号
    int port = 0;          ///< 0 = 协议默认端口
    std::string user;      ///< 已百分号解码
    std::string password;  ///< 已百分号解码
    std::string domain;    ///< SMB 域（凭据表填充）
    std::string share;     ///< 仅 SMB：共享名
    std::string path;      ///< 已解码；以 '/' 开头，根为空或 "/"
    bool valid = false;

    static Url parse(const std::string& text, std::string* error = nullptr);
    /// 重新拼成 URL；withPassword=false 时隐去密码。
    std::string str(bool withPassword = false) const;
    /// 凭据表键：scheme://host[:port]（含默认端口）。
    std::string hostKey() const;
    /// 父目录 URL；已在根时返回空串。
    std::string parent() const;
    bool isRoot() const;
};

bool isNetworkUrl(const std::string& url);
/// 只有 SMB 需要自定义 AVIO；其余协议交给 FFmpeg 自己的 sftp/ftp/http。
bool needsCustomIo(const std::string& url);
int defaultPort(const std::string& scheme);

struct DirEntry {
    std::string name;
    std::string url;      ///< 完整 URL（不含密码）
    bool isDir = false;
    int64_t size = 0;
    int64_t modified = 0; ///< Unix 秒；0 = 未知
};

struct Credentials {
    std::string user;
    std::string password;
    std::string domain;        ///< SMB 域 / 工作组
    std::string keyFile;       ///< SFTP 私钥（可选）
    std::string keyPassphrase; ///< 私钥口令（可选）
    std::string knownHosts;    ///< SFTP known_hosts（可选）
    bool anonymous = false;
    bool empty() const
    {
        return user.empty() && password.empty() && domain.empty() && keyFile.empty();
    }
};

/// 进程内凭据表。密码只保存在内存，不落盘。
class CredentialStore {
public:
    static CredentialStore& instance();

    void set(const std::string& hostKey, const Credentials& credentials);
    void remove(const std::string& hostKey);
    Credentials get(const std::string& hostKey) const;
    bool has(const std::string& hostKey) const;

    /// URL 自带 userinfo 时优先；否则按 hostKey 取凭据补齐 user/password/domain。
    Url withCredentials(const Url& url) const;

private:
    CredentialStore() = default;
    mutable std::mutex mutex_;
    std::map<std::string, Credentials> entries_;
};

/// HTTPS 使用的 CA 证书包路径（发行包里是 exe 旁的 cacert.pem）。
void setCaBundle(const std::string& path);
std::string caBundle();

class IFileSystem {
public:
    virtual ~IFileSystem() = default;
    virtual bool list(const Url& url, std::vector<DirEntry>* out, std::string* error) = 0;
    virtual bool stat(const Url& url, DirEntry* out, std::string* error) = 0;
};

class IFileSource {
public:
    virtual ~IFileSource() = default;

    /// 返回读取字节数；0 = EOF；<0 = 错误。
    virtual int read(uint8_t* buffer, int size) = 0;
    /// whence 用 SEEK_SET / SEEK_CUR / SEEK_END；返回新偏移或 <0。
    virtual int64_t seek(int64_t offset, int whence) = 0;
    virtual int64_t size() const = 0;
    virtual bool eof() const = 0;
    virtual std::string lastError() const = 0;
};

/// 按协议创建目录列举器；未编译对应后端时返回 nullptr 并写 error。
std::unique_ptr<IFileSystem> createFileSystem(const std::string& scheme, std::string* error);
/// 打开读取流（目前仅 SMB 需要；其它协议由 FFmpeg 直接打开）。
std::unique_ptr<IFileSource> openSource(const Url& url, std::string* error);

} // namespace cpap::net
