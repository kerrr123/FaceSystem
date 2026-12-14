// ============================================================================
//  passwordhasher.cpp —— 密码加盐哈希实现（需求文档 2.4 密码安全 / F01、F07）
//  算法：hash = SHA256(password + salt)，密码与盐按 UTF-8 取字节后拼接，
//        结果以十六进制小写字符串保存（长度 64）。
//  盐：32 位随机字符（去掉易混淆的 0/O、1/l），每个账号各自独立；
//      校验只做哈希比对，明文不经过任何持久化路径。
//  空值策略：盐或哈希为空视为“尚未设置密码”，一律判为不可登录（需求 2.6）。
// ============================================================================
#include "passwordhasher.h"

#include <QCryptographicHash>
#include <QRandomGenerator>

namespace PasswordHasher {

namespace {
// 盐的字符集：去掉容易混淆的字符（0/O、1/l），避免人工抄写密码时出错
const char kSaltChars[] =
    "abcdefghijkmnpqrstuvwxyzABCDEFGHJKLMNPQRSTUVWXYZ23456789";
const int kSaltLength = 32;   // 需求文档要求 32 位随机字符串
} // namespace

// 生成 32 位随机盐
QString makeSalt()
{
    QString salt;
    salt.reserve(kSaltLength);
    // 使用 Qt 全局随机数发生器（自动播种，无需手动 srand）
    for (int i = 0; i < kSaltLength; ++i) {
        const int idx = QRandomGenerator::global()->bounded(
            static_cast<int>(sizeof(kSaltChars) - 1));
        salt.append(QLatin1Char(kSaltChars[idx]));
    }
    return salt;
}

// SHA-256(密码 + 盐) → 十六进制小写字符串（长度 64）
QString hashPassword(const QString &password, const QString &salt)
{
    // 统一按 UTF-8 取字节，保证中文密码也不会出错
    const QByteArray raw = (password + salt).toUtf8();
    return QString::fromLatin1(
        QCryptographicHash::hash(raw, QCryptographicHash::Sha256).toHex());
}

// 校验明文密码是否与库中的盐/哈希匹配
bool verifyPassword(const QString &password, const QString &salt, const QString &hash)
{
    // 盐或哈希为空 = 该账号尚未设置密码，按“不可登录”处理（需求文档 2.6）
    if (salt.isEmpty() || hash.isEmpty())
        return false;
    return hashPassword(password, salt) == hash;
}

} // namespace PasswordHasher
