// SPDX-License-Identifier: LGPL-2.1-or-later
// 自带网络共享客户端的 URI / 凭据行为测试（不依赖第三方后端）。
#include <QtTest>

#include "cpap/pipeline/net_file.h"

using namespace cpap::net;

class NetFileTest : public QObject {
    Q_OBJECT

private slots:
    void parsesSmbShareAndPath();
    void hidesPasswordWhenFormatting();
    void parsesOtherSchemes();
    void buildsParentAndRoot();
    void mergesCredentials();
    void identifiesCustomIo();
};

void NetFileTest::parsesSmbShareAndPath()
{
    std::string error;
    const Url url = Url::parse("smb://DOMAIN%5Cuser:pa%3Ass@nas.local:445/media/ Movies/x.mkv", &error);
    QVERIFY2(url.valid, error.c_str());
    QCOMPARE(QString::fromStdString(url.scheme), QStringLiteral("smb"));
    QCOMPARE(QString::fromStdString(url.host), QStringLiteral("nas.local"));
    QCOMPARE(url.port, 445);
    QCOMPARE(QString::fromStdString(url.user), QStringLiteral("DOMAIN\\user"));
    QCOMPARE(QString::fromStdString(url.password), QStringLiteral("pa:ss"));
    QCOMPARE(QString::fromStdString(url.share), QStringLiteral("media"));
    QCOMPARE(QString::fromStdString(url.path), QStringLiteral("/ Movies/x.mkv"));
}

void NetFileTest::hidesPasswordWhenFormatting()
{
    const Url url = Url::parse("sftp://alice:secret@host.example:2222/home/alice");
    QVERIFY(url.valid);
    const QString hidden = QString::fromStdString(url.str(false));
    const QString shown = QString::fromStdString(url.str(true));
    QVERIFY(!hidden.contains(QStringLiteral("secret")));
    QVERIFY(hidden.contains(QStringLiteral("alice@host.example:2222")));
    QVERIFY(shown.contains(QStringLiteral("alice:secret@")));
}

void NetFileTest::parsesOtherSchemes()
{
    const Url ftp = Url::parse("ftp://u:p@127.0.0.1:2121/");
    QVERIFY(ftp.valid);
    QCOMPARE(QString::fromStdString(ftp.scheme), QStringLiteral("ftp"));
    QCOMPARE(ftp.port, 2121);
    QVERIFY(ftp.path.empty());

    const Url https = Url::parse("https://dav.example.com/files");
    QVERIFY(https.valid);
    QCOMPARE(QString::fromStdString(https.path), QStringLiteral("/files"));

    const Url bad = Url::parse("smb://server");
    QVERIFY(!bad.valid);   // SMB 需要共享名

    const Url legacy = Url::parse("smb1://old-nas/share/dir");
    QVERIFY(legacy.valid);
    QCOMPARE(QString::fromStdString(legacy.scheme), QStringLiteral("smb1"));
    QCOMPARE(QString::fromStdString(legacy.share), QStringLiteral("share"));
    QVERIFY(isNetworkUrl("smb1://old-nas/share"));
    QVERIFY(needsCustomIo("smb1://old-nas/share"));
    QCOMPARE(QString::fromStdString(legacy.parent()), QStringLiteral("smb1://old-nas/share"));
}

void NetFileTest::buildsParentAndRoot()
{
    const Url url = Url::parse("smb://nas/media/tv/show/ep1.mkv");
    QVERIFY(url.valid);
    QVERIFY(!url.isRoot());
    QCOMPARE(QString::fromStdString(url.parent()), QStringLiteral("smb://nas/media/tv/show"));

    const Url shareRoot = Url::parse("smb://nas/media");
    QVERIFY(shareRoot.isRoot());
    QVERIFY(shareRoot.parent().empty());

    const Url sftp = Url::parse("sftp://host/a/b");
    QCOMPARE(QString::fromStdString(sftp.parent()), QStringLiteral("sftp://host/a"));
    QVERIFY(Url::parse("sftp://host/").isRoot());
}

void NetFileTest::mergesCredentials()
{
    auto& store = CredentialStore::instance();
    store.set(QStringLiteral("smb://nas:445").toStdString(),
              Credentials{QStringLiteral("bob").toStdString(),
                          QStringLiteral("pw").toStdString(), QStringLiteral("WORKGROUP").toStdString()});

    const Url url = Url::parse("smb://nas/share");
    const Url authed = store.withCredentials(url);
    QCOMPARE(QString::fromStdString(authed.user), QStringLiteral("bob"));
    QCOMPARE(QString::fromStdString(authed.password), QStringLiteral("pw"));
    QCOMPARE(QString::fromStdString(authed.domain), QStringLiteral("WORKGROUP"));
    QVERIFY(authed.str(false).find("pw") == std::string::npos);
}

void NetFileTest::identifiesCustomIo()
{
    QVERIFY(isNetworkUrl("smb://nas/share"));
    QVERIFY(isNetworkUrl("sftp://host/"));
    QVERIFY(!isNetworkUrl("C:/media/movie.mkv"));
    QVERIFY(needsCustomIo("smb://nas/share"));
    QVERIFY(!needsCustomIo("https://host/file"));
    QVERIFY(!needsCustomIo("\\\\nas\\share"));
}

QTEST_MAIN(NetFileTest)
#include "test_net_file.moc"
